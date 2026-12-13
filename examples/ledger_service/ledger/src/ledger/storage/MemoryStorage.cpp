#include "ledger/storage/MemoryStorage.hpp"

#include "AccountDataValidator.hpp"
#include "JournalEntryDataValidator.hpp"
#include "MoneyConfigSumDataValidator.hpp"
#include "TransferDataValidator.hpp"
#include "ledger/core/CheckedArithmetic.hpp"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/Fatal.hpp>

#include <string_view>

namespace ledger
{

// The tables: the models themselves, by value, keyed by their strong ids (ids are 1, 2, … in
// insertion order; only a rollback removes one, the newest). A journal entry is kept whole, as the
// JournalEntryData it reads back as: its links, transfers and postings are written into it.
struct MemoryStorage::Data
{
  std::map<AccountId, AccountData> accounts;
  std::map<Account, AccountId> accountIds; // by what identifies the account
  std::map<JournalEntryId, JournalEntryData> journalEntries;
  std::map<IdempotencyKey, JournalEntryId> journalEntryByIdempotencyKey;
  std::map<JournalEntryId, JournalEntryId> reversalOf; // the reversed journal entry → the one reversing it
  std::map<JournalEntryLink, std::set<JournalEntryId>> journalEntriesByLink;
  std::map<TransferId, TransferData> transfers;
  std::map<AccountId, std::vector<PostingData>> postingsByAccount; // ascending seq
  std::map<AccountId, CheckpointData> checkpoints;
  std::uint32_t injectedFailures = 0;
};

namespace
{

StorageFailure missing(const std::string& what, std::uint64_t id) noexcept
{
  return storageFailure(StorageFault::Failed, "no " + what + " " + std::to_string(id));
}

// A strong value built from one its type always takes (a count plus one, a zero, any i64): a refusal
// is a programming error, like certain() for a model.
template<class T>
T certainValue(const boxpp::ValueResult<T>& r, std::string_view what) noexcept
{
  if (!r.value)
  {
    boxpp::fatal(std::string(what) + ": " + r.error.value_or("invalid"));
  }
  return *r.value;
}

// The id the next row of a table gets: one more than its count (only the newest row is ever removed).
template<class Id, class Table>
Id nextIdOf(const Table& table) noexcept
{
  const std::uint64_t count = table.size();
  return certainValue(Id::create(count + 1), "a memory storage id");
}

// A journal entry as stored, before its links, transfers and postings: the one the engine writes
// (NewJournalEntryData) with its id.
JournalEntryData::Fields journalEntryFields(const NewJournalEntryData& journalEntry, const JournalEntryId& id) noexcept
{
  return JournalEntryData::Fields{
    .template_id               = journalEntry.template_id(),
    .template_version          = journalEntry.template_version(),
    .reason_id                 = journalEntry.reason_id(),
    .service                   = journalEntry.service(),
    .idempotency_key           = journalEntry.idempotency_key(),
    .reverses_journal_entry_id = journalEntry.reverses_journal_entry_id(),
    .actor                     = journalEntry.actor(),
    .comment                   = journalEntry.comment(),
    .request_hash              = journalEntry.request_hash(),
    .metadata                  = journalEntry.metadata(),
    .id                        = id,
    .links                     = {},
    .transfers                 = {},
    .postings                  = {},
  };
}

// The ids of the journal entries carrying a link, ascending.
std::vector<JournalEntryId> linkedTo(const std::map<JournalEntryLink, std::set<JournalEntryId>>& index, const JournalEntryLink& link) noexcept
{
  const auto* const ids = boxpp::valueAt(index, link);
  return ids ? std::vector<JournalEntryId>(ids->begin(), ids->end()) : std::vector<JournalEntryId>{};
}

// A copy of the row with this id, if there is one.
template<class Id, class M>
StorageResult<std::optional<M>> copyOf(const std::map<Id, M>& table, const Id& id) noexcept
{
  const auto* const m = boxpp::valueAt(table, id);
  return StorageResult<std::optional<M>>::of(m ? std::optional<M>(*m) : std::nullopt);
}

// Up to `limit` rows after `after` (exclusive; absent: from the first), in id order.
template<class Id, class M>
std::vector<M> rowsAfter(const std::map<Id, M>& table, const std::optional<Id>& after, std::uint64_t limit) noexcept
{
  std::vector<M> out;
  for (auto it = after ? table.upper_bound(*after) : table.begin(); it != table.end() && out.size() < limit; ++it)
  {
    out.push_back(it->second);
  }
  return out;
}

} // namespace

class MemoryTx final : public StorageTx
{
public:
  explicit MemoryTx(MemoryStorage& s) noexcept : lock_(s.mutex_), d_(*s.data_)
  {
  }

  ~MemoryTx() override
  {
    if (!done_)
    {
      undoAll();
    }
  }

  StorageResult<AccountId> resolveAccount(const Account& account) noexcept override
  {
    if (const auto* const known = boxpp::valueAt(d_.accountIds, account))
    {
      return StorageResult<AccountId>::of(*known);
    }
    const AccountId id = nextIdOf<AccountId>(d_.accounts);
    d_.accounts.insert_or_assign(id,
                                 certain(AccountDataValidator::create({
                                           .money_type_id = account.money_type_id(),
                                           .currency_id   = account.currency_id(),
                                           .type_id       = account.type_id(),
                                           .owner_id      = account.owner_id(),
                                           .ref           = account.ref(),
                                           .balance       = certainValue(Cents::create(Amount{0}), "a new account's balance"),
                                           .status_id     = AccountStatus::Open,
                                           .id            = id,
                                           .seq           = certainValue(Seq::create(std::uint64_t{0}), "a new account's seq"),
                                         }),
                                         "a new account"));
    d_.accountIds.insert_or_assign(account, id);
    undo_.push_back(
      [this, account, id]() noexcept
      {
        d_.accountIds.erase(account);
        d_.accounts.erase(id);
      });
    return StorageResult<AccountId>::of(id);
  }

  StorageResult<std::vector<AccountData>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override
  {
    using R = StorageResult<std::vector<AccountData>>;
    if (d_.injectedFailures > 0)
    {
      --d_.injectedFailures;
      return R::fail(StorageFault::Retryable, "injected deadlock");
    }
    std::vector<AccountData> out;
    for (const auto& id : sortedIds)
    {
      const auto* const account = boxpp::valueAt(d_.accounts, id);
      if (!account)
      {
        return R::fail(missing("account", id.value()));
      }
      out.push_back(*account);
    }
    return R::of(std::move(out));
  }

  StorageResult<std::optional<JournalEntryHeaderData>> findByIdempotencyKey(const IdempotencyKey& key) noexcept override
  {
    using R              = StorageResult<std::optional<JournalEntryHeaderData>>;
    const auto* const id = boxpp::valueAt(d_.journalEntryByIdempotencyKey, key);
    if (!id)
    {
      return R::of(std::nullopt);
    }
    const auto* const journalEntry = boxpp::valueAt(d_.journalEntries, *id);
    if (!journalEntry)
    {
      return R::fail(missing("journal entry", id->value()));
    }
    return R::of(JournalEntryDataValidator::toJournalEntryHeaderData(*journalEntry));
  }

  StorageResult<std::optional<JournalEntryId>> findReversalOf(const JournalEntryId& id) noexcept override
  {
    return copyOf(d_.reversalOf, id);
  }

  StorageResult<std::vector<JournalEntryId>> journalEntriesWithLink(const JournalEntryLink& link) noexcept override
  {
    return StorageResult<std::vector<JournalEntryId>>::of(linkedTo(d_.journalEntriesByLink, link));
  }

  StorageResult<JournalEntryId> insertJournalEntry(const NewJournalEntryData& journalEntry) noexcept override
  {
    using R              = StorageResult<JournalEntryId>;
    const auto& key      = journalEntry.idempotency_key();
    const auto& reverses = journalEntry.reverses_journal_entry_id();
    if (key && d_.journalEntryByIdempotencyKey.contains(*key))
    {
      return R::fail(StorageFault::Duplicate, "duplicate idempotency key");
    }
    if (reverses && d_.reversalOf.contains(*reverses))
    {
      return R::fail(StorageFault::Duplicate, "duplicate reversal");
    }
    const JournalEntryId id = nextIdOf<JournalEntryId>(d_.journalEntries);
    d_.journalEntries.insert_or_assign(id, certain(JournalEntryDataValidator::create(journalEntryFields(journalEntry, id)), "a new journal entry"));
    if (key)
    {
      d_.journalEntryByIdempotencyKey.insert_or_assign(*key, id);
    }
    if (reverses)
    {
      d_.reversalOf.insert_or_assign(*reverses, id);
    }
    undo_.push_back(
      [this, key, reverses, id]() noexcept
      {
        if (key)
        {
          d_.journalEntryByIdempotencyKey.erase(*key);
        }
        if (reverses)
        {
          d_.reversalOf.erase(*reverses);
        }
        d_.journalEntries.erase(id);
      });
    return R::of(id);
  }

  StorageStatus insertLinks(const JournalEntryId& journalEntry, const std::vector<JournalEntryLink>& links) noexcept override
  {
    const auto* const stored = boxpp::valueAt(d_.journalEntries, journalEntry);
    if (!stored)
    {
      return missing("journal entry", journalEntry.value());
    }
    // A journal entry carries a link once (PostgreSQL's primary key): a repeated one writes none.
    std::set<JournalEntryLink> carried(stored->links().begin(), stored->links().end());
    for (const auto& link : links)
    {
      if (!carried.insert(link).second)
      {
        return storageFailure(StorageFault::Duplicate, "journal entry " + std::to_string(journalEntry.value()) + " already carries the link");
      }
    }
    // In the order PostgreSQL reads them back: type, then ref.
    auto fields = stored->fields();
    fields.links.assign(carried.begin(), carried.end());
    replace(d_.journalEntries, journalEntry, certain(JournalEntryDataValidator::create(fields), "a journal entry with its links"));
    for (const auto& link : links)
    {
      d_.journalEntriesByLink.try_emplace(link).first->second.insert(journalEntry);
      undo_.push_back(
        [this, link, journalEntry]() noexcept
        {
          if (auto* const ids = boxpp::valueAt(d_.journalEntriesByLink, link))
          {
            ids->erase(journalEntry);
            if (ids->empty())
            {
              d_.journalEntriesByLink.erase(link);
            }
          }
        });
    }
    return std::nullopt;
  }

  StorageResult<TransferId> insertTransfer(const NewTransferData& transfer) noexcept override
  {
    const JournalEntryId& journalEntry = transfer.journal_entry_id();
    const auto* const stored           = boxpp::valueAt(d_.journalEntries, journalEntry);
    if (!stored)
    {
      return StorageResult<TransferId>::fail(missing("journal entry", journalEntry.value()));
    }
    const TransferId id    = nextIdOf<TransferId>(d_.transfers);
    const TransferData row = certain(TransferDataValidator::create({
                                       .journal_entry_id = transfer.journal_entry_id(),
                                       .from_account_id  = transfer.from_account_id(),
                                       .to_account_id    = transfer.to_account_id(),
                                       .amount           = transfer.amount(),
                                       .group_ref        = transfer.group_ref(),
                                       .id               = id,
                                     }),
                                     "a new transfer");
    auto fields            = stored->fields();
    fields.transfers.push_back(row);
    replace(d_.journalEntries, journalEntry, certain(JournalEntryDataValidator::create(fields), "a journal entry with its transfers"));
    d_.transfers.insert_or_assign(id, row);
    undo_.push_back(
      [this, id]() noexcept
      {
        d_.transfers.erase(id);
      });
    return StorageResult<TransferId>::of(id);
  }

  StorageStatus insertPostings(const std::vector<PostingData>& postings) noexcept override
  {
    for (const auto& posting : postings)
    {
      const AccountId& account           = posting.account_id();
      const JournalEntryId& journalEntry = posting.journal_entry_id();
      const auto* const stored           = boxpp::valueAt(d_.journalEntries, journalEntry);
      if (!stored)
      {
        return missing("journal entry", journalEntry.value());
      }
      if (const auto* const ofAccount = boxpp::valueAt(d_.postingsByAccount, account))
      {
        const auto* const latest = boxpp::lastOf(*ofAccount);
        if (latest && posting.seq().value() <= latest->seq().value())
        {
          return storageFailure(StorageFault::Failed, "duplicate (account_id, seq)");
        }
      }
      auto fields = stored->fields();
      fields.postings.push_back(posting);
      replace(d_.journalEntries, journalEntry, certain(JournalEntryDataValidator::create(fields), "a journal entry with its postings"));
      d_.postingsByAccount.try_emplace(account).first->second.push_back(posting);
      undo_.push_back(
        [this, account]() noexcept
        {
          if (auto* const ofAccount = boxpp::valueAt(d_.postingsByAccount, account))
          {
            if (!ofAccount->empty())
            {
              ofAccount->pop_back();
            }
            if (ofAccount->empty())
            {
              d_.postingsByAccount.erase(account);
            }
          }
        });
    }
    return std::nullopt;
  }

  StorageResult<bool> updateAccount(const AccountData& updated, const Seq& expectedSeq) noexcept override
  {
    const AccountId& id      = updated.id();
    const auto* const stored = boxpp::valueAt(d_.accounts, id);
    if (!stored)
    {
      return StorageResult<bool>::fail(missing("account", id.value()));
    }
    if (stored->seq() != expectedSeq)
    {
      return StorageResult<bool>::of(false);
    }
    // Balance and seq from the engine's model; what identifies the account and its status stay.
    auto fields    = stored->fields();
    fields.balance = updated.balance();
    fields.seq     = updated.seq();
    replace(d_.accounts, id, certain(AccountDataValidator::create(fields), "an updated account"));
    return StorageResult<bool>::of(true);
  }

  StorageStatus closeAccount(const AccountId& id) noexcept override
  {
    const auto* const stored = boxpp::valueAt(d_.accounts, id);
    if (!stored)
    {
      return missing("account", id.value());
    }
    if (stored->status_id() != AccountStatus::Open)
    {
      return std::nullopt;
    }
    auto fields      = stored->fields();
    fields.status_id = AccountStatus::Closed;
    replace(d_.accounts, id, certain(AccountDataValidator::create(fields), "a closed account"));
    return std::nullopt;
  }

  StorageResult<std::optional<JournalEntryData>> loadJournalEntry(const JournalEntryId& id) noexcept override
  {
    return copyOf(d_.journalEntries, id);
  }

  StorageResult<std::optional<AccountData>> loadAccount(const AccountId& id) noexcept override
  {
    return copyOf(d_.accounts, id);
  }

  StorageStatus commit() noexcept override
  {
    undo_.clear();
    done_ = true;
    return std::nullopt;
  }

  StorageStatus rollback() noexcept override
  {
    undoAll();
    done_ = true;
    return std::nullopt;
  }

private:
  // Puts a row's next model in its table; the undo puts back the one it replaced.
  template<class Id, class M>
  void replace(std::map<Id, M>& table, const Id& id, const M& next) noexcept
  {
    if (const auto* const previous = boxpp::valueAt(table, id))
    {
      undo_.push_back(
        [&table, id, before = *previous]() noexcept
        {
          table.insert_or_assign(id, before);
        });
    }
    table.insert_or_assign(id, next);
  }

  void undoAll() noexcept
  {
    // In reverse order: each step undoes one insert or replacement, so the tables and their
    // indexes return to what they were before the transaction.
    for (auto it = undo_.rbegin(); it != undo_.rend(); ++it)
    {
      if (*it)
      {
        (*it)();
      }
    }
    undo_.clear();
  }

  std::unique_lock<std::recursive_mutex> lock_;
  MemoryStorage::Data& d_;
  std::vector<std::function<void()>> undo_;
  bool done_ = false;
};

MemoryStorage::MemoryStorage() noexcept : data_(std::make_unique<Data>())
{
}

MemoryStorage::~MemoryStorage() = default;

StorageResult<std::unique_ptr<StorageTx>> MemoryStorage::begin() noexcept
{
  return StorageResult<std::unique_ptr<StorageTx>>::of(std::make_unique<MemoryTx>(*this));
}

StorageResult<std::optional<AccountData>> MemoryStorage::findAccount(const Account& account) noexcept
{
  const std::lock_guard g(mutex_);
  const auto* const id = boxpp::valueAt(data_->accountIds, account);
  return id ? copyOf(data_->accounts, *id) : StorageResult<std::optional<AccountData>>::of(std::nullopt);
}

StorageResult<std::optional<AccountData>> MemoryStorage::account(const AccountId& id) noexcept
{
  const std::lock_guard g(mutex_);
  return copyOf(data_->accounts, id);
}

StorageResult<std::vector<AccountData>> MemoryStorage::accountsOfOwner(const OwnerId& owner, const std::vector<AccountType>& types) noexcept
{
  const std::lock_guard g(mutex_);
  const std::set<AccountType> wanted(types.begin(), types.end());
  std::vector<AccountData> out;
  for (const auto& [id, a] : data_->accounts)
  {
    if (a.owner_id() == owner && wanted.contains(a.type_id()))
    {
      out.push_back(a);
    }
  }
  return StorageResult<std::vector<AccountData>>::of(std::move(out));
}

StorageResult<std::optional<JournalEntryData>> MemoryStorage::journalEntry(const JournalEntryId& id) noexcept
{
  const std::lock_guard g(mutex_);
  return copyOf(data_->journalEntries, id);
}

StorageResult<std::vector<JournalEntryId>> MemoryStorage::journalEntriesByLink(const JournalEntryLink& link) noexcept
{
  const std::lock_guard g(mutex_);
  return StorageResult<std::vector<JournalEntryId>>::of(linkedTo(data_->journalEntriesByLink, link));
}

StorageResult<std::optional<JournalEntryId>> MemoryStorage::latestJournalEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept
{
  const std::lock_guard g(mutex_);
  std::optional<JournalEntryId> latest;
  for (const auto& account : accounts)
  {
    const auto* const postings = boxpp::valueAt(data_->postingsByAccount, account);
    if (!postings)
    {
      continue;
    }
    for (const auto& p : *postings)
    {
      const JournalEntryId& id       = p.journal_entry_id();
      const auto* const journalEntry = boxpp::valueAt(data_->journalEntries, id);
      if (journalEntry && journalEntry->template_id() == templ && (!latest || *latest < id))
      {
        latest = id;
      }
    }
  }
  return StorageResult<std::optional<JournalEntryId>>::of(latest);
}

StorageResult<std::vector<TransferData>> MemoryStorage::transfersOf(const AccountId& account, std::uint64_t limit) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<TransferData> out;
  for (const auto& [id, t] : data_->transfers)
  {
    if (out.size() >= limit)
    {
      break;
    }
    if (t.from_account_id() == account || t.to_account_id() == account)
    {
      out.push_back(t);
    }
  }
  return StorageResult<std::vector<TransferData>>::of(std::move(out));
}

StorageResult<std::vector<AccountData>> MemoryStorage::accountsAfter(const std::optional<AccountId>& after, std::uint64_t limit) noexcept
{
  const std::lock_guard g(mutex_);
  return StorageResult<std::vector<AccountData>>::of(rowsAfter(data_->accounts, after, limit));
}

StorageResult<std::vector<PostingData>> MemoryStorage::postingsOf(const AccountId& account, const std::optional<Seq>& afterSeq) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<PostingData> out;
  if (const auto* const postings = boxpp::valueAt(data_->postingsByAccount, account))
  {
    for (const auto& p : *postings)
    {
      if (!afterSeq || afterSeq->value() < p.seq().value())
      {
        out.push_back(p);
      }
    }
  }
  return StorageResult<std::vector<PostingData>>::of(std::move(out));
}

StorageResult<std::vector<JournalEntryData>> MemoryStorage::journalEntriesAfter(const std::optional<JournalEntryId>& after, std::uint64_t limit) noexcept
{
  const std::lock_guard g(mutex_);
  return StorageResult<std::vector<JournalEntryData>>::of(rowsAfter(data_->journalEntries, after, limit));
}

namespace
{
// Σ balance per money config of the accounts `pred` takes, ascending by money config.
template<class Pred>
StorageResult<std::vector<MoneyConfigSumData>> sumsWhere(const std::map<AccountId, AccountData>& accounts, Pred pred) noexcept
{
  using R = StorageResult<std::vector<MoneyConfigSumData>>;
  std::map<MoneyConfig, Amount> sums;
  for (const auto& [id, a] : accounts)
  {
    if (!pred(a))
    {
      continue;
    }
    const MoneyConfig moneyConfig = AccountDataValidator::toMoneyConfig(a);
    Amount& sum                   = sums.try_emplace(moneyConfig, Amount{0}).first->second;
    const auto next               = checked::add(sum, a.balance().value());
    if (!next)
    {
      return R::fail(StorageFault::Failed, "the balances of money config " + toText(moneyConfig) + " overflow");
    }
    sum = *next;
  }
  std::vector<MoneyConfigSumData> out;
  for (const auto& [moneyConfig, total] : sums)
  {
    out.push_back(certain(MoneyConfigSumDataValidator::create({
                            .money_type_id = moneyConfig.money_type_id(),
                            .currency_id   = moneyConfig.currency_id(),
                            .sum           = certainValue(Cents::create(total), "a sum of balances"),
                          }),
                          "a sum of balances"));
  }
  return R::of(std::move(out));
}
} // namespace

StorageResult<std::vector<MoneyConfigSumData>> MemoryStorage::balanceSumsByMoneyConfig() noexcept
{
  const std::lock_guard g(mutex_);
  return sumsWhere(data_->accounts,
                   [](const AccountData&) noexcept
                   {
                     return true;
                   });
}

StorageResult<std::vector<MoneyConfigSumData>> MemoryStorage::balanceSumsOfType(AccountType type) noexcept
{
  const std::lock_guard g(mutex_);
  return sumsWhere(data_->accounts,
                   [type](const AccountData& a) noexcept
                   {
                     return a.type_id() == type;
                   });
}

StorageResult<std::optional<CheckpointData>> MemoryStorage::checkpoint(const AccountId& account) noexcept
{
  const std::lock_guard g(mutex_);
  return copyOf(data_->checkpoints, account);
}

StorageStatus MemoryStorage::saveCheckpoint(const CheckpointData& checkpoint) noexcept
{
  const std::lock_guard g(mutex_);
  data_->checkpoints.insert_or_assign(checkpoint.account_id(), checkpoint);
  return std::nullopt;
}

void MemoryStorage::tamperBalance(const AccountId& id, Amount balance) noexcept
{
  const std::lock_guard g(mutex_);
  const auto* const stored = boxpp::valueAt(data_->accounts, id);
  if (!stored)
  {
    return;
  }
  // Any i64 is a valid balance (Cents), so the account always builds.
  auto fields    = stored->fields();
  fields.balance = certainValue(Cents::create(balance), "a tampered balance");
  data_->accounts.insert_or_assign(id, certain(AccountDataValidator::create(fields), "a tampered account"));
}

void MemoryStorage::injectRetryableFailures(std::uint32_t count) noexcept
{
  const std::lock_guard g(mutex_);
  data_->injectedFailures = count;
}

} // namespace ledger
