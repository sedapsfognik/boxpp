#include "ledger/core/errors.h"
#include "ledger/storage/memory_storage.h"

#include <algorithm>
#include <functional>
#include <set>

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
  std::map<AccountId, Checkpoint> checkpoints;
  int injectedFailures = 0;

  AccountRecord& acc(AccountId id)
  {
    return accounts.at(id - 1);
  }
  JournalEntryRecord& ent(JournalEntryId id)
  {
    return entries.at(id - 1);
  }
};

class MemoryTx final : public StorageTx
{
public:
  explicit MemoryTx(MemoryStorage& s) : lock_(s.mutex_), d_(*s.data_)
  {
  }
  ~MemoryTx() override
  {
    if (!done_)
      undoAll();
  }

  AccountId resolveAccount(const AccountKey& key) override
  {
    auto it = d_.accountByKey.find(key);
    if (it != d_.accountByKey.end())
      return it->second;
    AccountRecord rec;
    rec.id  = d_.accounts.size() + 1;
    rec.key = key;
    d_.accounts.push_back(rec);
    d_.accountByKey.emplace(key, rec.id);
    undo_.push_back(
      [this, key]
      {
        d_.accountByKey.erase(key);
        d_.accounts.pop_back();
      });
    return rec.id;
  }

  std::vector<AccountState> lockAccounts(const std::vector<AccountId>& sortedIds) override
  {
    if (d_.injectedFailures > 0)
    {
      --d_.injectedFailures;
      throw RetryableError("injected deadlock");
    }
    std::vector<AccountState> out;
    for (auto id : sortedIds)
    {
      const auto& a = d_.acc(id);
      out.push_back(AccountState{ a.id, a.balance, a.seq, a.open, true });
    }
    return out;
  }

  std::optional<ExistingEntry> findByIdempotencyKey(const std::string& key) override
  {
    auto it = d_.entryByIdempotencyKey.find(key);
    if (it == d_.entryByIdempotencyKey.end())
      return std::nullopt;
    return ExistingEntry{ it->second, d_.ent(it->second).requestHash };
  }

  std::optional<JournalEntryId> findReversalOf(JournalEntryId id) override
  {
    auto it = d_.reversalOf.find(id);
    if (it == d_.reversalOf.end())
      return std::nullopt;
    return it->second;
  }

  JournalEntryId insertEntry(const NewJournalEntry& e) override
  {
    if (e.idempotencyKey && d_.entryByIdempotencyKey.count(*e.idempotencyKey))
    {
      throw DuplicateEntryError("duplicate idempotency key");
    }
    if (e.reverses && d_.reversalOf.count(*e.reverses))
      throw DuplicateEntryError("duplicate reversal");
    JournalEntryRecord rec;
    rec.id             = d_.entries.size() + 1;
    rec.templ          = e.templ;
    rec.reason         = e.reason;
    rec.service        = e.service;
    rec.idempotencyKey = e.idempotencyKey;
    rec.requestHash    = e.requestHash;
    rec.metadataJson   = e.metadataJson;
    rec.reverses       = e.reverses;
    rec.actor          = e.actor;
    rec.comment        = e.comment;
    d_.entries.push_back(rec);
    if (e.idempotencyKey)
      d_.entryByIdempotencyKey.emplace(*e.idempotencyKey, rec.id);
    if (e.reverses)
      d_.reversalOf.emplace(*e.reverses, rec.id);
    undo_.push_back(
      [this, e]
      {
        if (e.idempotencyKey)
          d_.entryByIdempotencyKey.erase(*e.idempotencyKey);
        if (e.reverses)
          d_.reversalOf.erase(*e.reverses);
        d_.entries.pop_back();
      });
    return rec.id;
  }

  void insertLinks(JournalEntryId entry, const std::vector<Link>& links) override
  {
    for (const auto& l : links)
    {
      d_.ent(entry).links.push_back(l);
      auto it = d_.entriesByLink.emplace(l, entry);
      undo_.push_back(
        [this, it]
        {
          d_.entriesByLink.erase(it);
        });
    }
  }

  TransferId insertTransfer(JournalEntryId entry, AccountId from, AccountId to, Amount amount, const std::optional<std::string>& groupRef) override
  {
    TransferRecord t{ d_.transfers.size() + 1, from, to, amount, groupRef };
    d_.transfers.push_back(t);
    d_.ent(entry).transfers.push_back(t);
    undo_.push_back(
      [this]
      {
        d_.transfers.pop_back();
      });
    return t.id;
  }

  void insertPostings(const std::vector<PostingRecord>& postings) override
  {
    for (const auto& p : postings)
    {
      auto& list = d_.postingsByAccount[p.accountId];
      if (!list.empty() && list.back().seq >= p.seq)
        throw StorageError("duplicate (account_id, seq)");
      list.push_back(p);
      d_.ent(p.entryId).postings.push_back(p);
      undo_.push_back(
        [this, id = p.accountId]
        {
          d_.postingsByAccount[id].pop_back();
        });
    }
  }

  bool updateAccount(AccountId id, Amount balance, Seq newSeq, Seq expectedSeq) override
  {
    auto& a = d_.acc(id);
    if (a.seq != expectedSeq)
      return false;
    undo_.push_back(
      [this, id, b = a.balance, s = a.seq]
      {
        d_.acc(id).balance = b;
        d_.acc(id).seq     = s;
      });
    a.balance = balance;
    a.seq     = newSeq;
    return true;
  }

  void closeAccount(AccountId id) override
  {
    auto& a = d_.acc(id);
    if (!a.open)
      return;
    a.open = false;
    undo_.push_back(
      [this, id]
      {
        d_.acc(id).open = true;
      });
  }

  std::optional<JournalEntryRecord> loadEntry(JournalEntryId id) override
  {
    if (id == 0 || id > d_.entries.size())
      return std::nullopt;
    return d_.ent(id);
  }

  std::optional<AccountRecord> loadAccount(AccountId id) override
  {
    if (id == 0 || id > d_.accounts.size())
      return std::nullopt;
    return d_.acc(id);
  }

  void commit() override
  {
    undo_.clear();
    done_ = true;
  }
  void rollback() override
  {
    undoAll();
    done_ = true;
  }

private:
  void undoAll()
  {
    // Entry rows hold copies of links/transfers/postings; popping the entry discards them, so the
    // undo log only needs to restore indexes and counters, in reverse order.
    for (auto it = undo_.rbegin(); it != undo_.rend(); ++it)
      (*it)();
    undo_.clear();
  }

  std::unique_lock<std::recursive_mutex> lock_;
  MemoryStorage::Data& d_;
  std::vector<std::function<void()>> undo_;
  bool done_ = false;
};

MemoryStorage::MemoryStorage() : data_(std::make_unique<Data>())
{
}
MemoryStorage::~MemoryStorage() = default;

std::unique_ptr<StorageTx> MemoryStorage::begin()
{
  return std::make_unique<MemoryTx>(*this);
}

std::optional<AccountRecord> MemoryStorage::findAccount(const AccountKey& key)
{
  std::lock_guard g(mutex_);
  auto it = data_->accountByKey.find(key);
  if (it == data_->accountByKey.end())
    return std::nullopt;
  return data_->acc(it->second);
}

std::optional<AccountRecord> MemoryStorage::account(AccountId id)
{
  std::lock_guard g(mutex_);
  if (id == 0 || id > data_->accounts.size())
    return std::nullopt;
  return data_->acc(id);
}

std::vector<AccountRecord> MemoryStorage::accountsOfOwner(OwnerId owner, const std::vector<AccountTypeId>& types)
{
  std::lock_guard g(mutex_);
  std::set<AccountTypeId> wanted(types.begin(), types.end());
  std::vector<AccountRecord> out;
  for (const auto& a : data_->accounts)
  {
    if (a.key.owner == owner && wanted.count(a.key.type))
      out.push_back(a);
  }
  return out;
}

std::optional<JournalEntryRecord> MemoryStorage::entry(JournalEntryId id)
{
  std::lock_guard g(mutex_);
  if (id == 0 || id > data_->entries.size())
    return std::nullopt;
  return data_->ent(id);
}

std::vector<JournalEntryId> MemoryStorage::entriesByLink(const Link& link)
{
  std::lock_guard g(mutex_);
  std::vector<JournalEntryId> out;
  auto [b, e] = data_->entriesByLink.equal_range(link);
  for (auto it = b; it != e; ++it)
    out.push_back(it->second);
  std::sort(out.begin(), out.end());
  return out;
}

std::optional<JournalEntryId> MemoryStorage::latestEntryOf(const std::vector<AccountId>& accounts, TemplateId templ)
{
  std::lock_guard g(mutex_);
  std::optional<JournalEntryId> latest;
  for (AccountId a : accounts)
  {
    auto it = data_->postingsByAccount.find(a);
    if (it == data_->postingsByAccount.end())
      continue;
    for (const auto& p : it->second)
    {
      if (data_->ent(p.entryId).templ.id == templ && (!latest || p.entryId > *latest))
        latest = p.entryId;
    }
  }
  return latest;
}

std::vector<TransferRecord> MemoryStorage::transfersOf(AccountId account, std::size_t limit)
{
  std::lock_guard g(mutex_);
  std::vector<TransferRecord> out;
  for (const auto& t : data_->transfers)
  {
    if (out.size() >= limit)
      break;
    if (t.fromId == account || t.toId == account)
      out.push_back(t);
  }
  return out;
}

std::vector<AccountRecord> MemoryStorage::accountsAfter(AccountId afterId, std::size_t limit)
{
  std::lock_guard g(mutex_);
  std::vector<AccountRecord> out;
  for (std::size_t i = afterId; i < data_->accounts.size() && out.size() < limit; ++i)
    out.push_back(data_->accounts[i]);
  return out;
}

std::vector<PostingRecord> MemoryStorage::postingsOf(AccountId account, Seq afterSeq)
{
  std::lock_guard g(mutex_);
  std::vector<PostingRecord> out;
  auto it = data_->postingsByAccount.find(account);
  if (it == data_->postingsByAccount.end())
    return out;
  for (const auto& p : it->second)
  {
    if (p.seq > afterSeq)
      out.push_back(p);
  }
  return out;
}

std::vector<JournalEntryRecord> MemoryStorage::entriesAfter(JournalEntryId afterId, std::size_t limit)
{
  std::lock_guard g(mutex_);
  std::vector<JournalEntryRecord> out;
  for (std::size_t i = afterId; i < data_->entries.size() && out.size() < limit; ++i)
    out.push_back(data_->entries[i]);
  return out;
}

std::vector<StorageReader::UnitSum> MemoryStorage::balanceSumsByUnit()
{
  std::lock_guard g(mutex_);
  std::map<Unit, Amount> sums;
  for (const auto& a : data_->accounts)
    sums[a.key.unit] += a.balance;
  std::vector<UnitSum> out;
  for (const auto& [u, s] : sums)
    out.push_back(UnitSum{ u, s });
  return out;
}

std::vector<StorageReader::UnitSum> MemoryStorage::balanceSumsOfType(AccountTypeId type)
{
  std::lock_guard g(mutex_);
  std::map<Unit, Amount> sums;
  for (const auto& a : data_->accounts)
  {
    if (a.key.type == type)
      sums[a.key.unit] += a.balance;
  }
  std::vector<UnitSum> out;
  for (const auto& [u, s] : sums)
    out.push_back(UnitSum{ u, s });
  return out;
}

std::optional<StorageReader::Checkpoint> MemoryStorage::checkpoint(AccountId account)
{
  std::lock_guard g(mutex_);
  auto it = data_->checkpoints.find(account);
  if (it == data_->checkpoints.end())
    return std::nullopt;
  return it->second;
}

void MemoryStorage::saveCheckpoint(AccountId account, Checkpoint cp)
{
  std::lock_guard g(mutex_);
  data_->checkpoints[account] = cp;
}

void MemoryStorage::tamperBalance(AccountId id, Amount balance)
{
  std::lock_guard g(mutex_);
  data_->acc(id).balance = balance;
}

void MemoryStorage::injectRetryableFailures(int count)
{
  std::lock_guard g(mutex_);
  data_->injectedFailures = count;
}

} // namespace ledger
