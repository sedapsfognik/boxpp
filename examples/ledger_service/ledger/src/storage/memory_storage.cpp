#include "ledger/storage/memory_storage.h"

#include "ledger/core/checked.h"
#include "ledger/storage/rows.h"

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <utility>

#include <boxpp/safe.hpp>

namespace ledger
{

// Every table holds models, never nullptr: each insert checks what it stores.
struct MemoryStorage::Data
{
  // A journal entry's row and what was written with it: the parts of its JournalEntryData.
  struct Entry
  {
    JournalEntryHeaderData::CPtr row;
    std::vector<JournalEntryLink> links;
    std::vector<TransferData> transfers;
    std::vector<PostingData> postings;
  };

  std::vector<AccountData::CPtr> accounts; // id = index + 1
  std::map<AccountKey, AccountId> accountByKey;
  std::vector<Entry> entries; // id = index + 1
  std::map<std::string, JournalEntryId> entryByIdempotencyKey;
  std::map<JournalEntryId, JournalEntryId> reversalOf;
  std::multimap<Link, JournalEntryId> entriesByLink;
  std::vector<TransferData::CPtr> transfers; // id = index + 1
  std::map<AccountId, std::vector<PostingData::CPtr>> postingsByAccount;
  std::map<AccountId, CheckpointData::CPtr> checkpoints;
  std::uint32_t injectedFailures = 0;

  AccountData::CPtr* acc(AccountId id) noexcept
  {
    return id == 0 ? nullptr : boxpp::elementAt(accounts, id - 1);
  }

  // The stored account, or nullptr.
  const AccountData* account(AccountId id) noexcept
  {
    const auto* const slot = acc(id);
    return slot ? slot->get() : nullptr;
  }

  Entry* ent(JournalEntryId id) noexcept
  {
    return id == 0 ? nullptr : boxpp::elementAt(entries, id - 1);
  }
};

namespace
{
StorageFailure missing(const std::string& what, std::uint64_t id) noexcept
{
  return storageFailure(StorageFault::Failed, "no " + what + " " + std::to_string(id));
}

// Why a result holds no model: its failure, or a model that is missing (which stored() never gives).
template<class T>
StorageFailure failureOf(const StorageResult<T>& r) noexcept
{
  return r.failure.value_or(storageFailure(StorageFault::Corrupt, "a stored model is missing"));
}

// The entry with everything it posted, or nullptr when there is no entry.
StorageResult<JournalEntryData::CPtr> storedJournalEntryOf(const MemoryStorage::Data::Entry* e) noexcept
{
  using R = StorageResult<JournalEntryData::CPtr>;
  if (!e)
  {
    return R::of(nullptr);
  }
  if (!e->row)
  {
    return R::fail(StorageFault::Corrupt, "a journal entry has no row");
  }
  return stored(rows::storedJournalEntry(*e->row, e->links, e->transfers, e->postings));
}

// The ids of the entries carrying a link, ascending.
std::vector<JournalEntryId> entriesLinkedTo(const std::multimap<Link, JournalEntryId>& index, const Link& link) noexcept
{
  std::vector<JournalEntryId> out;
  const auto [b, e] = index.equal_range(link);
  for (auto it = b; it != e; ++it)
  {
    out.push_back(it->second);
  }
  std::sort(out.begin(), out.end());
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

  StorageResult<AccountId> resolveAccount(const AccountKey& key) noexcept override
  {
    using R       = StorageResult<AccountId>;
    const auto it = d_.accountByKey.find(key);
    if (it != d_.accountByKey.end())
    {
      return R::of(it->second);
    }
    const AccountId id = d_.accounts.size() + 1;
    auto row           = stored(rows::account(id, key, 0, 0, ledger_api::AccountStatus::Open));
    if (!row.value)
    {
      return R::fail(failureOf(row));
    }
    d_.accounts.push_back(std::move(row.value));
    d_.accountByKey.emplace(key, id);
    undo_.push_back(
      [this, key]() noexcept
      {
        d_.accountByKey.erase(key);
        if (!d_.accounts.empty())
        {
          d_.accounts.pop_back();
        }
      });
    return R::of(id);
  }

  StorageResult<std::vector<AccountData::CPtr>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override
  {
    using R = StorageResult<std::vector<AccountData::CPtr>>;
    if (d_.injectedFailures > 0)
    {
      --d_.injectedFailures;
      return R::fail(StorageFault::Retryable, "injected deadlock");
    }
    std::vector<AccountData::CPtr> out;
    for (const auto id : sortedIds)
    {
      const auto* const slot = d_.acc(id);
      if (!slot || !*slot)
      {
        return R::fail(missing("account", id));
      }
      out.push_back(*slot);
    }
    return R::of(std::move(out));
  }

  StorageResult<JournalEntryHeaderData::CPtr> findByIdempotencyKey(const std::string& key) noexcept override
  {
    using R       = StorageResult<JournalEntryHeaderData::CPtr>;
    const auto it = d_.entryByIdempotencyKey.find(key);
    if (it == d_.entryByIdempotencyKey.end())
    {
      return R::of(nullptr);
    }
    const auto* const e = d_.ent(it->second);
    if (!e || !e->row)
    {
      return R::fail(missing("journal entry", it->second));
    }
    return R::of(e->row);
  }

  StorageResult<std::optional<JournalEntryId>> findReversalOf(JournalEntryId id) noexcept override
  {
    const auto it = d_.reversalOf.find(id);
    return StorageResult<std::optional<JournalEntryId>>::of(it == d_.reversalOf.end() ? std::nullopt : std::optional<JournalEntryId>(it->second));
  }

  StorageResult<std::vector<JournalEntryId>> entriesWithLink(const Link& link) noexcept override
  {
    return StorageResult<std::vector<JournalEntryId>>::of(entriesLinkedTo(d_.entriesByLink, link));
  }

  StorageResult<JournalEntryId> insertEntry(const NewJournalEntryData& entry) noexcept override
  {
    using R                                      = StorageResult<JournalEntryId>;
    const auto& idempotencyKey                   = entry.idempotency_key();
    const auto& reversesEntryId                  = entry.reverses_journal_entry_id();
    const std::optional<std::string> key         = idempotencyKey ? std::optional<std::string>(idempotencyKey->value()) : std::nullopt;
    const std::optional<JournalEntryId> reverses = reversesEntryId ? std::optional<JournalEntryId>(reversesEntryId->value()) : std::nullopt;
    if (key && d_.entryByIdempotencyKey.contains(*key))
    {
      return R::fail(StorageFault::Duplicate, "duplicate idempotency key");
    }
    if (reverses && d_.reversalOf.contains(*reverses))
    {
      return R::fail(StorageFault::Duplicate, "duplicate reversal");
    }
    const JournalEntryId id = d_.entries.size() + 1;
    auto row                = stored(rows::journalEntry(id, entry));
    if (!row.value)
    {
      return R::fail(failureOf(row));
    }
    d_.entries.push_back(MemoryStorage::Data::Entry{
      .row       = std::move(row.value),
      .links     = {},
      .transfers = {},
      .postings  = {},
    });
    if (key)
    {
      d_.entryByIdempotencyKey.emplace(*key, id);
    }
    if (reverses)
    {
      d_.reversalOf.emplace(*reverses, id);
    }
    undo_.push_back(
      [this, key, reverses]() noexcept
      {
        if (key)
        {
          d_.entryByIdempotencyKey.erase(*key);
        }
        if (reverses)
        {
          d_.reversalOf.erase(*reverses);
        }
        if (!d_.entries.empty())
        {
          d_.entries.pop_back();
        }
      });
    return R::of(id);
  }

  StorageStatus insertLinks(JournalEntryId entry, const std::vector<Link>& links) noexcept override
  {
    auto* const e = d_.ent(entry);
    if (!e)
    {
      return missing("journal entry", entry);
    }
    // Every link's model first, so a link its model refuses writes none.
    const auto models = stored(rows::all<JournalEntryLink>(links,
                                                           [](const Link& l) noexcept
                                                           {
                                                             return rows::value(rows::journalEntryLink(l));
                                                           }));
    if (models.failure)
    {
      return models.failure;
    }
    for (const auto& model : models.value)
    {
      e->links.push_back(model);
      const auto it = d_.entriesByLink.emplace(rows::link(model), entry);
      undo_.push_back(
        [this, entry, it]() noexcept
        {
          d_.entriesByLink.erase(it);
          if (auto* const owner = d_.ent(entry); owner && !owner->links.empty())
          {
            owner->links.pop_back();
          }
        });
    }
    return std::nullopt;
  }

  StorageResult<TransferId> insertTransfer(const NewTransferData& transfer) noexcept override
  {
    using R                    = StorageResult<TransferId>;
    const JournalEntryId entry = transfer.journal_entry_id().value();
    auto* const e              = d_.ent(entry);
    if (!e)
    {
      return R::fail(missing("journal entry", entry));
    }
    const TransferId id = d_.transfers.size() + 1;
    auto row            = stored(rows::transfer(id, transfer));
    if (!row.value)
    {
      return R::fail(failureOf(row));
    }
    e->transfers.push_back(*row.value);
    d_.transfers.push_back(std::move(row.value));
    undo_.push_back(
      [this, entry]() noexcept
      {
        if (!d_.transfers.empty())
        {
          d_.transfers.pop_back();
        }
        if (auto* const owner = d_.ent(entry); owner && !owner->transfers.empty())
        {
          owner->transfers.pop_back();
        }
      });
    return R::of(id);
  }

  StorageStatus insertPostings(const std::vector<PostingData::CPtr>& postings) noexcept override
  {
    for (const auto& row : postings)
    {
      if (!row)
      {
        return storageFailure(StorageFault::Failed, "a posting is missing (nullptr)");
      }
      const AccountId account      = row->account_id().value();
      const JournalEntryId entryId = row->journal_entry_id().value();
      auto& list                   = d_.postingsByAccount.try_emplace(account).first->second;
      const auto* const latest     = boxpp::lastOf(list);
      if (latest && *latest && (*latest)->seq().value() >= row->seq().value())
      {
        return storageFailure(StorageFault::Failed, "duplicate (account_id, seq)");
      }
      auto* const e = d_.ent(entryId);
      if (!e)
      {
        return missing("journal entry", entryId);
      }
      list.push_back(row);
      e->postings.push_back(*row);
      undo_.push_back(
        [this, account, entryId]() noexcept
        {
          if (auto* const ofAccount = boxpp::valueAt(d_.postingsByAccount, account); ofAccount && !ofAccount->empty())
          {
            ofAccount->pop_back();
          }
          if (auto* const owner = d_.ent(entryId); owner && !owner->postings.empty())
          {
            owner->postings.pop_back();
          }
        });
    }
    return std::nullopt;
  }

  StorageResult<bool> updateAccount(AccountId id, Amount balance, Seq newSeq, Seq expectedSeq) noexcept override
  {
    using R             = StorageResult<bool>;
    auto* const slot    = d_.acc(id);
    const auto* const a = d_.account(id);
    if (!slot || !a)
    {
      return R::fail(missing("account", id));
    }
    if (a->seq().value() != expectedSeq)
    {
      return R::of(false);
    }
    auto next = stored(rows::withBalance(*a, balance, newSeq));
    if (!next.value)
    {
      return R::fail(failureOf(next));
    }
    replace(*slot, id, std::move(next.value));
    return R::of(true);
  }

  StorageStatus closeAccount(AccountId id) noexcept override
  {
    auto* const slot    = d_.acc(id);
    const auto* const a = d_.account(id);
    if (!slot || !a)
    {
      return missing("account", id);
    }
    if (a->status_id() != ledger_api::AccountStatus::Open)
    {
      return std::nullopt;
    }
    auto next = stored(rows::withStatus(*a, ledger_api::AccountStatus::Closed));
    if (!next.value)
    {
      return failureOf(next);
    }
    replace(*slot, id, std::move(next.value));
    return std::nullopt;
  }

  StorageResult<JournalEntryData::CPtr> loadEntry(JournalEntryId id) noexcept override
  {
    return storedJournalEntryOf(d_.ent(id));
  }

  StorageResult<AccountData::CPtr> loadAccount(AccountId id) noexcept override
  {
    const auto* const slot = d_.acc(id);
    return StorageResult<AccountData::CPtr>::of(slot ? *slot : nullptr);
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
  // Puts the account's next model in its slot; the undo puts the one it replaced back.
  void replace(AccountData::CPtr& slot, AccountId id, AccountData::CPtr next) noexcept
  {
    undo_.push_back(
      [this, id, previous = slot]() noexcept
      {
        if (auto* const s = d_.acc(id))
        {
          *s = previous;
        }
      });
    slot = std::move(next);
  }

  void undoAll() noexcept
  {
    // In reverse order: each step undoes one insert or replacement, so the tables and their
    // indexes return to what they were before the transaction.
    for (auto it = undo_.rbegin(); it != undo_.rend(); ++it)
    {
      (*it)();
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

StorageResult<AccountData::CPtr> MemoryStorage::findAccount(const AccountKey& key) noexcept
{
  const std::lock_guard g(mutex_);
  const auto it          = data_->accountByKey.find(key);
  const auto* const slot = it == data_->accountByKey.end() ? nullptr : data_->acc(it->second);
  return StorageResult<AccountData::CPtr>::of(slot ? *slot : nullptr);
}

StorageResult<AccountData::CPtr> MemoryStorage::account(AccountId id) noexcept
{
  const std::lock_guard g(mutex_);
  const auto* const slot = data_->acc(id);
  return StorageResult<AccountData::CPtr>::of(slot ? *slot : nullptr);
}

StorageResult<std::vector<AccountData::CPtr>> MemoryStorage::accountsOfOwner(OwnerId owner, const std::vector<AccountType>& types) noexcept
{
  const std::lock_guard g(mutex_);
  const std::set<AccountType> wanted(types.begin(), types.end());
  std::vector<AccountData::CPtr> out;
  for (const auto& a : data_->accounts)
  {
    if (a && a->owner_id().value() == owner && wanted.contains(a->type_id()))
    {
      out.push_back(a);
    }
  }
  return StorageResult<std::vector<AccountData::CPtr>>::of(std::move(out));
}

StorageResult<JournalEntryData::CPtr> MemoryStorage::entry(JournalEntryId id) noexcept
{
  const std::lock_guard g(mutex_);
  return storedJournalEntryOf(data_->ent(id));
}

StorageResult<std::vector<JournalEntryId>> MemoryStorage::entriesByLink(const Link& link) noexcept
{
  const std::lock_guard g(mutex_);
  return StorageResult<std::vector<JournalEntryId>>::of(entriesLinkedTo(data_->entriesByLink, link));
}

StorageResult<std::optional<JournalEntryId>> MemoryStorage::latestEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept
{
  const std::lock_guard g(mutex_);
  std::optional<JournalEntryId> latest;
  for (const AccountId a : accounts)
  {
    const auto* const postings = boxpp::valueAt(data_->postingsByAccount, a);
    if (!postings)
    {
      continue;
    }
    for (const auto& p : *postings)
    {
      if (!p)
      {
        continue;
      }
      const JournalEntryId id = p->journal_entry_id().value();
      const auto* const e     = data_->ent(id);
      if (e && e->row && e->row->template_id() == templ && (!latest || id > *latest))
      {
        latest = id;
      }
    }
  }
  return StorageResult<std::optional<JournalEntryId>>::of(latest);
}

StorageResult<std::vector<TransferData::CPtr>> MemoryStorage::transfersOf(AccountId account, std::uint64_t limit) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<TransferData::CPtr> out;
  for (const auto& t : data_->transfers)
  {
    if (out.size() >= limit)
    {
      break;
    }
    if (t && (t->from_account_id().value() == account || t->to_account_id().value() == account))
    {
      out.push_back(t);
    }
  }
  return StorageResult<std::vector<TransferData::CPtr>>::of(std::move(out));
}

StorageResult<std::vector<AccountData::CPtr>> MemoryStorage::accountsAfter(AccountId afterId, std::uint64_t limit) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<AccountData::CPtr> out;
  for (std::uint64_t i = afterId; out.size() < limit; ++i)
  {
    const auto* const a = boxpp::elementAt(data_->accounts, i);
    if (!a)
    {
      break;
    }
    out.push_back(*a);
  }
  return StorageResult<std::vector<AccountData::CPtr>>::of(std::move(out));
}

StorageResult<std::vector<PostingData::CPtr>> MemoryStorage::postingsOf(AccountId account, Seq afterSeq) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<PostingData::CPtr> out;
  if (const auto* const postings = boxpp::valueAt(data_->postingsByAccount, account))
  {
    for (const auto& p : *postings)
    {
      if (p && p->seq().value() > afterSeq)
      {
        out.push_back(p);
      }
    }
  }
  return StorageResult<std::vector<PostingData::CPtr>>::of(std::move(out));
}

StorageResult<std::vector<JournalEntryData::CPtr>> MemoryStorage::entriesAfter(JournalEntryId afterId, std::uint64_t limit) noexcept
{
  using R = StorageResult<std::vector<JournalEntryData::CPtr>>;
  const std::lock_guard g(mutex_);
  std::vector<JournalEntryData::CPtr> out;
  for (std::uint64_t i = afterId; out.size() < limit; ++i)
  {
    const auto* const e = boxpp::elementAt(data_->entries, i);
    if (!e)
    {
      break;
    }
    auto model = storedJournalEntryOf(e);
    if (!model.value)
    {
      return R::fail(failureOf(model));
    }
    out.push_back(std::move(model.value));
  }
  return R::of(std::move(out));
}

namespace
{
template<class Pred>
StorageResult<std::vector<UnitSumData::CPtr>> sumsWhere(const std::vector<AccountData::CPtr>& accounts, Pred pred) noexcept
{
  using R = StorageResult<std::vector<UnitSumData::CPtr>>;
  std::map<Unit, Amount> sums;
  for (const auto& a : accounts)
  {
    if (!a || !pred(*a))
    {
      continue;
    }
    const Unit unit = rows::unitOf(*a);
    Amount& sum     = sums.try_emplace(unit, 0).first->second;
    const auto next = checked::add(sum, a->balance().value());
    if (!next)
    {
      return R::fail(StorageFault::Failed, "the balances of unit " + unit.toString() + " overflow");
    }
    sum = *next;
  }
  std::vector<UnitSumData::CPtr> out;
  for (const auto& [u, s] : sums)
  {
    auto row = stored(rows::unitSum(u, s));
    if (!row.value)
    {
      return R::fail(failureOf(row));
    }
    out.push_back(std::move(row.value));
  }
  return R::of(std::move(out));
}
} // namespace

StorageResult<std::vector<UnitSumData::CPtr>> MemoryStorage::balanceSumsByUnit() noexcept
{
  const std::lock_guard g(mutex_);
  return sumsWhere(data_->accounts,
                   [](const AccountData&) noexcept
                   {
                     return true;
                   });
}

StorageResult<std::vector<UnitSumData::CPtr>> MemoryStorage::balanceSumsOfType(AccountType type) noexcept
{
  const std::lock_guard g(mutex_);
  return sumsWhere(data_->accounts,
                   [type](const AccountData& a) noexcept
                   {
                     return a.type_id() == type;
                   });
}

StorageResult<CheckpointData::CPtr> MemoryStorage::checkpoint(AccountId account) noexcept
{
  const std::lock_guard g(mutex_);
  const auto* const row = boxpp::valueAt(data_->checkpoints, account);
  return StorageResult<CheckpointData::CPtr>::of(row ? *row : nullptr);
}

StorageStatus MemoryStorage::saveCheckpoint(const CheckpointData& row) noexcept
{
  const std::lock_guard g(mutex_);
  data_->checkpoints.insert_or_assign(row.account_id().value(), std::make_shared<CheckpointData>(row));
  return std::nullopt;
}

void MemoryStorage::tamperBalance(AccountId id, Amount balance) noexcept
{
  const std::lock_guard g(mutex_);
  auto* const slot    = data_->acc(id);
  const auto* const a = data_->account(id);
  if (!slot || !a)
  {
    return;
  }
  // Any i64 is a valid balance, so the model always builds; a refusal leaves the account as it is.
  const auto next = rows::withBalance(*a, balance, a->seq().value());
  if (next.value && *next.value)
  {
    *slot = *next.value;
  }
}

void MemoryStorage::injectRetryableFailures(std::uint32_t count) noexcept
{
  const std::lock_guard g(mutex_);
  data_->injectedFailures = count;
}

} // namespace ledger
