#include "ledger/storage/memory_storage.h"

#include "ledger/core/checked.h"
#include "ledger/storage/rows.h"

#include <algorithm>
#include <functional>
#include <set>
#include <utility>

#include <boxpp/safe.hpp>

namespace ledger
{

struct MemoryStorage::Data
{
  std::vector<AccountRecord> accounts; // id = index + 1
  std::map<AccountKey, AccountId> accountByKey;
  std::vector<JournalEntryRecord> entries; // id = index + 1
  std::map<std::string, JournalEntryId> entryByIdempotencyKey;
  std::map<JournalEntryId, JournalEntryId> reversalOf;
  std::multimap<Link, JournalEntryId> entriesByLink;
  std::vector<TransferRecord> transfers; // id = index + 1
  std::map<AccountId, std::vector<PostingRecord>> postingsByAccount;

  // How far reconciliation verified an account (CheckpointRow's raw values).
  struct Verified
  {
    Seq seq        = 0;
    Amount balance = 0;
  };

  std::map<AccountId, Verified> checkpoints;
  std::uint32_t injectedFailures = 0;

  AccountRecord* acc(AccountId id) noexcept
  {
    return id == 0 ? nullptr : boxpp::elementAt(accounts, id - 1);
  }

  JournalEntryRecord* ent(JournalEntryId id) noexcept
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

// The model of a row, or nullptr when there is no row.
template<class T, class R, class Fn>
StorageResult<T> storedIfAny(const R* raw, Fn&& toModel) noexcept
{
  if (!raw)
  {
    return StorageResult<T>::of(nullptr);
  }
  return stored(std::forward<Fn>(toModel)(*raw));
}

// The models of every row, or the first row that breaks its model (Corrupt).
template<class T, class R, class Fn>
StorageResult<std::vector<T>> storedAll(const std::vector<R>& raw, Fn&& toModel) noexcept
{
  return stored(rows::all<T>(raw, std::forward<Fn>(toModel)));
}

// An entry's header, as it was written (what JournalEntryRow is built from).
NewJournalEntry headerOf(const JournalEntryRecord& e) noexcept
{
  return NewJournalEntry{
    .templ          = e.templ,
    .reason         = e.reason,
    .service        = e.service,
    .idempotencyKey = e.idempotencyKey,
    .requestHash    = e.requestHash,
    .metadataJson   = e.metadataJson,
    .reverses       = e.reverses,
    .actor          = e.actor,
    .comment        = e.comment,
  };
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
    const auto it = d_.accountByKey.find(key);
    if (it != d_.accountByKey.end())
    {
      return StorageResult<AccountId>::of(it->second);
    }
    const AccountId id = d_.accounts.size() + 1;
    d_.accounts.push_back(AccountRecord{
      .id  = id,
      .key = key,
    });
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
    return StorageResult<AccountId>::of(id);
  }

  StorageResult<std::vector<AccountRow::CPtr>> lockAccounts(const std::vector<AccountId>& sortedIds) noexcept override
  {
    using R = StorageResult<std::vector<AccountRow::CPtr>>;
    if (d_.injectedFailures > 0)
    {
      --d_.injectedFailures;
      return R::fail(StorageFault::Retryable, "injected deadlock");
    }
    std::vector<AccountRow::CPtr> out;
    for (const auto id : sortedIds)
    {
      const auto* const a = d_.acc(id);
      if (!a)
      {
        return R::fail(missing("account", id));
      }
      auto row = stored(rows::account(*a));
      if (row.failure)
      {
        return R::fail(std::move(*row.failure));
      }
      out.push_back(std::move(row.value));
    }
    return R::of(std::move(out));
  }

  StorageResult<JournalEntryRow::CPtr> findByIdempotencyKey(const std::string& key) noexcept override
  {
    using R       = StorageResult<JournalEntryRow::CPtr>;
    const auto it = d_.entryByIdempotencyKey.find(key);
    if (it == d_.entryByIdempotencyKey.end())
    {
      return R::of(nullptr);
    }
    const auto* const e = d_.ent(it->second);
    if (!e)
    {
      return R::fail(missing("journal entry", it->second));
    }
    return stored(rows::journalEntry(e->id, headerOf(*e)));
  }

  StorageResult<std::optional<JournalEntryId>> findReversalOf(JournalEntryId id) noexcept override
  {
    const auto it = d_.reversalOf.find(id);
    return StorageResult<std::optional<JournalEntryId>>::of(it == d_.reversalOf.end() ? std::nullopt : std::optional<JournalEntryId>(it->second));
  }

  StorageResult<std::vector<JournalEntryId>> entriesWithLink(const Link& link) noexcept override
  {
    std::vector<JournalEntryId> out;
    const auto [b, e] = d_.entriesByLink.equal_range(link);
    for (auto it = b; it != e; ++it)
    {
      out.push_back(it->second);
    }
    std::sort(out.begin(), out.end());
    return StorageResult<std::vector<JournalEntryId>>::of(std::move(out));
  }

  StorageResult<JournalEntryId> insertEntry(const NewEntry& entry) noexcept override
  {
    using R      = StorageResult<JournalEntryId>;
    const auto e = rows::raw(entry);
    if (e.idempotencyKey && d_.entryByIdempotencyKey.count(*e.idempotencyKey))
    {
      return R::fail(StorageFault::Duplicate, "duplicate idempotency key");
    }
    if (e.reverses && d_.reversalOf.count(*e.reverses))
    {
      return R::fail(StorageFault::Duplicate, "duplicate reversal");
    }
    const JournalEntryId id = d_.entries.size() + 1;
    d_.entries.push_back(JournalEntryRecord{
      .id             = id,
      .templ          = e.templ,
      .reason         = e.reason,
      .service        = e.service,
      .idempotencyKey = e.idempotencyKey,
      .requestHash    = e.requestHash,
      .metadataJson   = e.metadataJson,
      .reverses       = e.reverses,
      .actor          = e.actor,
      .comment        = e.comment,
    });
    if (e.idempotencyKey)
    {
      d_.entryByIdempotencyKey.emplace(*e.idempotencyKey, id);
    }
    if (e.reverses)
    {
      d_.reversalOf.emplace(*e.reverses, id);
    }
    undo_.push_back(
      [this, e]() noexcept
      {
        if (e.idempotencyKey)
        {
          d_.entryByIdempotencyKey.erase(*e.idempotencyKey);
        }
        if (e.reverses)
        {
          d_.reversalOf.erase(*e.reverses);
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
    for (const auto& l : links)
    {
      e->links.push_back(l);
      const auto it = d_.entriesByLink.emplace(l, entry);
      undo_.push_back(
        [this, it]() noexcept
        {
          d_.entriesByLink.erase(it);
        });
    }
    return std::nullopt;
  }

  StorageResult<TransferId> insertTransfer(const NewTransfer& transfer) noexcept override
  {
    const auto in = rows::raw(transfer);
    auto* const e = d_.ent(in.entryId);
    if (!e)
    {
      return StorageResult<TransferId>::fail(missing("journal entry", in.entryId));
    }
    const TransferRecord t{
      .id       = d_.transfers.size() + 1,
      .entryId  = in.entryId,
      .fromId   = in.fromId,
      .toId     = in.toId,
      .amount   = in.amount,
      .groupRef = in.groupRef,
    };
    d_.transfers.push_back(t);
    e->transfers.push_back(t);
    undo_.push_back(
      [this]() noexcept
      {
        if (!d_.transfers.empty())
        {
          d_.transfers.pop_back();
        }
      });
    return StorageResult<TransferId>::of(t.id);
  }

  StorageStatus insertPostings(const std::vector<PostingRow::CPtr>& postings) noexcept override
  {
    for (const auto& row : postings)
    {
      if (!row)
      {
        return storageFailure(StorageFault::Failed, "a posting is missing (nullptr)");
      }
      const auto p             = rows::raw(*row);
      auto& list               = d_.postingsByAccount.try_emplace(p.accountId).first->second;
      const auto* const latest = boxpp::lastOf(list);
      if (latest && latest->seq >= p.seq)
      {
        return storageFailure(StorageFault::Failed, "duplicate (account_id, seq)");
      }
      auto* const e = d_.ent(p.entryId);
      if (!e)
      {
        return missing("journal entry", p.entryId);
      }
      list.push_back(p);
      e->postings.push_back(p);
      undo_.push_back(
        [this, id = p.accountId]() noexcept
        {
          if (auto* const postings = boxpp::valueAt(d_.postingsByAccount, id); postings && !postings->empty())
          {
            postings->pop_back();
          }
        });
    }
    return std::nullopt;
  }

  StorageResult<bool> updateAccount(AccountId id, Amount balance, Seq newSeq, Seq expectedSeq) noexcept override
  {
    auto* const a = d_.acc(id);
    if (!a)
    {
      return StorageResult<bool>::fail(missing("account", id));
    }
    if (a->seq != expectedSeq)
    {
      return StorageResult<bool>::of(false);
    }
    undo_.push_back(
      [this, id, b = a->balance, s = a->seq]() noexcept
      {
        if (auto* const account = d_.acc(id))
        {
          account->balance = b;
          account->seq     = s;
        }
      });
    a->balance = balance;
    a->seq     = newSeq;
    return StorageResult<bool>::of(true);
  }

  StorageStatus closeAccount(AccountId id) noexcept override
  {
    auto* const a = d_.acc(id);
    if (!a)
    {
      return missing("account", id);
    }
    if (!a->open)
    {
      return std::nullopt;
    }
    a->open = false;
    undo_.push_back(
      [this, id]() noexcept
      {
        if (auto* const account = d_.acc(id))
        {
          account->open = true;
        }
      });
    return std::nullopt;
  }

  StorageResult<StoredEntry::CPtr> loadEntry(JournalEntryId id) noexcept override
  {
    return storedIfAny<StoredEntry::CPtr>(d_.ent(id), rows::storedEntry);
  }

  StorageResult<AccountRow::CPtr> loadAccount(AccountId id) noexcept override
  {
    return storedIfAny<AccountRow::CPtr>(d_.acc(id), rows::account);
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
  void undoAll() noexcept
  {
    // Entry rows hold copies of links/transfers/postings; popping the entry discards them, so the
    // undo log only needs to restore indexes and counters, in reverse order.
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

StorageResult<AccountRow::CPtr> MemoryStorage::findAccount(const AccountKey& key) noexcept
{
  const std::lock_guard g(mutex_);
  const auto it       = data_->accountByKey.find(key);
  const auto* const a = it == data_->accountByKey.end() ? nullptr : data_->acc(it->second);
  return storedIfAny<AccountRow::CPtr>(a, rows::account);
}

StorageResult<AccountRow::CPtr> MemoryStorage::account(AccountId id) noexcept
{
  const std::lock_guard g(mutex_);
  return storedIfAny<AccountRow::CPtr>(data_->acc(id), rows::account);
}

StorageResult<std::vector<AccountRow::CPtr>> MemoryStorage::accountsOfOwner(OwnerId owner, const std::vector<AccountType>& types) noexcept
{
  const std::lock_guard g(mutex_);
  const std::set<AccountType> wanted(types.begin(), types.end());
  std::vector<AccountRecord> out;
  for (const auto& a : data_->accounts)
  {
    if (a.key.owner == owner && wanted.count(a.key.type))
    {
      out.push_back(a);
    }
  }
  return storedAll<AccountRow::CPtr>(out, rows::account);
}

StorageResult<StoredEntry::CPtr> MemoryStorage::entry(JournalEntryId id) noexcept
{
  const std::lock_guard g(mutex_);
  return storedIfAny<StoredEntry::CPtr>(data_->ent(id), rows::storedEntry);
}

StorageResult<std::vector<JournalEntryId>> MemoryStorage::entriesByLink(const Link& link) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<JournalEntryId> out;
  const auto [b, e] = data_->entriesByLink.equal_range(link);
  for (auto it = b; it != e; ++it)
  {
    out.push_back(it->second);
  }
  std::sort(out.begin(), out.end());
  return StorageResult<std::vector<JournalEntryId>>::of(std::move(out));
}

StorageResult<std::optional<JournalEntryId>> MemoryStorage::latestEntryOf(const std::vector<AccountId>& accounts, JournalTemplate templ) noexcept
{
  const std::lock_guard g(mutex_);
  std::optional<JournalEntryId> latest;
  for (const AccountId a : accounts)
  {
    const auto it = data_->postingsByAccount.find(a);
    if (it == data_->postingsByAccount.end())
    {
      continue;
    }
    for (const auto& p : it->second)
    {
      const auto* const e = data_->ent(p.entryId);
      if (e && e->templ.id == templ && (!latest || p.entryId > *latest))
      {
        latest = p.entryId;
      }
    }
  }
  return StorageResult<std::optional<JournalEntryId>>::of(latest);
}

StorageResult<std::vector<TransferRow::CPtr>> MemoryStorage::transfersOf(AccountId account, std::uint64_t limit) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<TransferRecord> out;
  for (const auto& t : data_->transfers)
  {
    if (out.size() >= limit)
    {
      break;
    }
    if (t.fromId == account || t.toId == account)
    {
      out.push_back(t);
    }
  }
  return storedAll<TransferRow::CPtr>(out, rows::transfer);
}

StorageResult<std::vector<AccountRow::CPtr>> MemoryStorage::accountsAfter(AccountId afterId, std::uint64_t limit) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<AccountRecord> out;
  for (std::uint64_t i = afterId; out.size() < limit; ++i)
  {
    const auto* const a = boxpp::elementAt(data_->accounts, i);
    if (!a)
    {
      break;
    }
    out.push_back(*a);
  }
  return storedAll<AccountRow::CPtr>(out, rows::account);
}

StorageResult<std::vector<PostingRow::CPtr>> MemoryStorage::postingsOf(AccountId account, Seq afterSeq) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<PostingRecord> out;
  const auto it = data_->postingsByAccount.find(account);
  if (it != data_->postingsByAccount.end())
  {
    for (const auto& p : it->second)
    {
      if (p.seq > afterSeq)
      {
        out.push_back(p);
      }
    }
  }
  return storedAll<PostingRow::CPtr>(out, rows::posting);
}

StorageResult<std::vector<StoredEntry::CPtr>> MemoryStorage::entriesAfter(JournalEntryId afterId, std::uint64_t limit) noexcept
{
  const std::lock_guard g(mutex_);
  std::vector<JournalEntryRecord> out;
  for (std::uint64_t i = afterId; out.size() < limit; ++i)
  {
    const auto* const e = boxpp::elementAt(data_->entries, i);
    if (!e)
    {
      break;
    }
    out.push_back(*e);
  }
  return storedAll<StoredEntry::CPtr>(out, rows::storedEntry);
}

namespace
{
template<class Pred>
StorageResult<std::vector<UnitSum::CPtr>> sumsWhere(const std::vector<AccountRecord>& accounts, Pred pred) noexcept
{
  using R = StorageResult<std::vector<UnitSum::CPtr>>;
  std::map<Unit, Amount> sums;
  for (const auto& a : accounts)
  {
    if (!pred(a))
    {
      continue;
    }
    Amount& sum     = sums.try_emplace(a.key.unit, 0).first->second;
    const auto next = checked::add(sum, a.balance);
    if (!next)
    {
      return R::fail(StorageFault::Failed, "the balances of unit " + a.key.unit.toString() + " overflow");
    }
    sum = *next;
  }
  std::vector<UnitSum::CPtr> out;
  for (const auto& [u, s] : sums)
  {
    auto row = stored(rows::unitSum(u, s));
    if (row.failure)
    {
      return R::fail(std::move(*row.failure));
    }
    out.push_back(std::move(row.value));
  }
  return R::of(std::move(out));
}
} // namespace

StorageResult<std::vector<UnitSum::CPtr>> MemoryStorage::balanceSumsByUnit() noexcept
{
  const std::lock_guard g(mutex_);
  return sumsWhere(data_->accounts,
                   [](const AccountRecord&) noexcept
                   {
                     return true;
                   });
}

StorageResult<std::vector<UnitSum::CPtr>> MemoryStorage::balanceSumsOfType(AccountType type) noexcept
{
  const std::lock_guard g(mutex_);
  return sumsWhere(data_->accounts,
                   [type](const AccountRecord& a) noexcept
                   {
                     return a.key.type == type;
                   });
}

StorageResult<CheckpointRow::CPtr> MemoryStorage::checkpoint(AccountId account) noexcept
{
  const std::lock_guard g(mutex_);
  const auto* const v = boxpp::valueAt(data_->checkpoints, account);
  if (!v)
  {
    return StorageResult<CheckpointRow::CPtr>::of(nullptr);
  }
  return stored(rows::checkpoint(account, v->seq, v->balance));
}

StorageStatus MemoryStorage::saveCheckpoint(const CheckpointRow& row) noexcept
{
  const std::lock_guard g(mutex_);
  data_->checkpoints.insert_or_assign(row.account_id().value(),
                                      Data::Verified{
                                        .seq     = row.verified_seq().value(),
                                        .balance = row.verified_balance().value(),
                                      });
  return std::nullopt;
}

void MemoryStorage::tamperBalance(AccountId id, Amount balance) noexcept
{
  const std::lock_guard g(mutex_);
  if (auto* const a = data_->acc(id))
  {
    a->balance = balance;
  }
}

void MemoryStorage::injectRetryableFailures(std::uint32_t count) noexcept
{
  const std::lock_guard g(mutex_);
  data_->injectedFailures = count;
}

} // namespace ledger
