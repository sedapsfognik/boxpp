#include "ledger/core/errors.h"
#include "ledger/core/validation.h"
#include "ledger/engine/ledger.h"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>

namespace ledger
{

namespace
{

PostOutcome fail(PostResult r, std::string message)
{
  PostOutcome o;
  o.result  = r;
  o.message = std::move(message);
  return o;
}

PostOutcome existing(PostResult r, JournalEntryId id, std::string message = {})
{
  PostOutcome o;
  o.result  = r;
  o.entryId = id;
  o.message = std::move(message);
  return o;
}

class LockedView final : public BalanceView
{
public:
  explicit LockedView(const std::map<AccountKey, AccountState>& states) : states_(states)
  {
  }
  Amount balance(const AccountKey& key) const override
  {
    return get(key).balance;
  }
  bool isOpen(const AccountKey& key) const override
  {
    return get(key).open;
  }

private:
  const AccountState& get(const AccountKey& key) const
  {
    auto it = states_.find(key);
    if (it == states_.end())
      throw std::logic_error("planner read an undeclared account: " + key.toString());
    return it->second;
  }
  const std::map<AccountKey, AccountState>& states_;
};

PostOutcome checkIdempotency(StorageTx& tx, const std::optional<std::string>& key, const std::string& hash)
{
  if (!key)
    return fail(PostResult::Invalid, {});
  auto found = tx.findByIdempotencyKey(*key);
  if (!found)
    return fail(PostResult::Invalid, {});
  if (found->requestHash != hash)
  {
    return existing(PostResult::IdempotencyConflict, found->id, "idempotency key " + *key + " was used for a different request");
  }
  return existing(PostResult::AlreadyPosted, found->id);
}

} // namespace

Ledger::Ledger(std::shared_ptr<const Catalog> catalog, std::shared_ptr<Storage> storage, LedgerOptions options)
  : catalog_(std::move(catalog)), storage_(std::move(storage)), options_(options)
{
  if (!catalog_ || !storage_)
    throw std::invalid_argument("Ledger needs a catalog and a storage");
}

namespace
{

void rollbackQuietly(std::unique_ptr<StorageTx>& tx)
{
  if (!tx)
    return;
  try
  {
    tx->rollback();
  }
  catch (...)
  {
  }
}

PostOutcome unavailable(std::string why)
{
  PostOutcome out;
  out.result  = PostResult::Unavailable;
  out.message = std::move(why);
  return out;
}

} // namespace

// The self-contained calls (post, reverse, closeAccount) never throw on a storage failure: a
// database that fails, or stays busy through every retry, is PostResult::Unavailable. Only a
// programming error (anything that isn't a StorageError) propagates. postInTransaction is different:
// it throws RetryableError, because its caller has to retry its whole transaction.
template<class Fn>
PostOutcome Ledger::withRetries(Fn&& fn)
{
  for (int attempt = 0;; ++attempt)
  {
    std::unique_ptr<StorageTx> tx;
    try
    {
      tx              = storage_->begin();
      PostOutcome out = fn(*tx);
      if (out.result == PostResult::Posted || !out.closed.empty())
        tx->commit();
      else
        tx->rollback();
      return out;
    }
    catch (const RetryableError& e)
    {
      rollbackQuietly(tx);
      if (attempt + 1 >= options_.maxRetries)
        return unavailable("the database stayed busy through " + std::to_string(options_.maxRetries) + " attempts: " + e.what());
    }
    catch (const StorageError& e)
    {
      rollbackQuietly(tx);
      return unavailable(e.what());
    }
    catch (...)
    {
      rollbackQuietly(tx);
      throw;
    }
  }
}

PostOutcome Ledger::post(const JournalEntrySpec& spec)
{
  return withRetries(
    [&](StorageTx& tx)
    {
      return postCore(tx, spec, false, std::nullopt);
    });
}

PostOutcome Ledger::postInTransaction(StorageTx& tx, const JournalEntrySpec& spec)
{
  return postCore(tx, spec, false, std::nullopt);
}

PostOutcome
Ledger::reverse(JournalEntryId id, ReasonCode reason, const std::string& service, std::optional<std::string> actor, std::optional<std::string> comment)
{
  return withRetries(
    [&](StorageTx& tx)
    {
      return buildAndPostReversal(tx, id, reason, service, actor, comment);
    });
}

PostOutcome Ledger::reverseInTransaction(
  StorageTx& tx, JournalEntryId id, ReasonCode reason, const std::string& service, std::optional<std::string> actor, std::optional<std::string> comment)
{
  return buildAndPostReversal(tx, id, reason, service, std::move(actor), std::move(comment));
}

PostOutcome Ledger::buildAndPostReversal(
  StorageTx& tx, JournalEntryId id, ReasonCode reason, const std::string& service, std::optional<std::string> actor, std::optional<std::string> comment)
{
  auto original = tx.loadEntry(id);
  if (!original)
    return fail(PostResult::Invalid, "no journal entry " + std::to_string(id));
  if (original->reverses)
    return fail(PostResult::Invalid, "a reversal can't be reversed");

  JournalEntrySpec spec;
  spec.templ          = original->templ;
  spec.reason         = reason;
  spec.service        = service;
  spec.idempotencyKey = "reverse:" + std::to_string(id);
  spec.links          = original->links;
  spec.actor          = std::move(actor);
  spec.comment        = std::move(comment);
  std::map<AccountId, AccountKey> keys;
  for (const auto& t : original->transfers)
  {
    for (AccountId aid : { t.fromId, t.toId })
    {
      if (!keys.count(aid))
      {
        auto acc = tx.loadAccount(aid);
        if (!acc)
          throw StorageError("journal entry references a missing account");
        keys.emplace(aid, acc->key);
      }
    }
    spec.transfers.push_back(TransferSpec{ keys.at(t.toId), keys.at(t.fromId), t.amount, t.groupRef });
  }
  return postCore(tx, spec, true, id);
}

PostOutcome Ledger::postCore(StorageTx& tx, const JournalEntrySpec& spec, bool reversal, std::optional<JournalEntryId> reverses)
{
  if (auto err = validateSpec(*catalog_, spec, reversal))
    return fail(PostResult::Invalid, *err);
  const TemplateDef& templ = *catalog_->templ(spec.templ);
  const std::string hash   = requestHash(spec);

  // 1. Resolve (or lazily create) every declared account, then lock them in ascending id order.
  std::set<AccountKey> declared;
  for (const auto& t : spec.transfers)
  {
    declared.insert(t.from);
    declared.insert(t.to);
  }
  declared.insert(spec.reads.begin(), spec.reads.end());
  declared.insert(spec.closeAfter.begin(), spec.closeAfter.end());

  std::map<AccountKey, AccountId> ids;
  for (const auto& key : declared)
    ids.emplace(key, tx.resolveAccount(key));
  std::vector<AccountId> sorted;
  for (const auto& [key, id] : ids)
    sorted.push_back(id);
  std::sort(sorted.begin(), sorted.end());
  sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
  auto lockedStates = tx.lockAccounts(sorted);
  if (lockedStates.size() != sorted.size())
    throw StorageError("lockAccounts returned the wrong number of rows");
  std::map<AccountId, AccountState> byId;
  for (std::size_t i = 0; i < sorted.size(); ++i)
    byId.emplace(sorted[i], lockedStates[i]);
  std::map<AccountKey, AccountState> states;
  for (const auto& [key, id] : ids)
    states.emplace(key, byId.at(id));

  // 2. Idempotency, checked under the locks with a locking read so a concurrent twin is seen.
  if (spec.idempotencyKey)
  {
    auto idem = checkIdempotency(tx, spec.idempotencyKey, hash);
    if (idem.result != PostResult::Invalid)
      return idem;
  }
  if (reverses)
  {
    if (auto rev = tx.findReversalOf(*reverses))
      return existing(PostResult::AlreadyPosted, *rev);
  }

  // 3. Planner: decisions on locked balances.
  std::vector<TransferSpec> transfers = spec.transfers;
  std::vector<AccountKey> closeAfter  = spec.closeAfter;
  if (spec.planner)
  {
    LockedView view(states);
    Plan plan;
    try
    {
      plan = spec.planner(view);
    }
    catch (const std::logic_error& e)
    {
      return fail(PostResult::Invalid, e.what());
    }
    if (plan.reject)
      return fail(PostResult::PreconditionFailed, *plan.reject);
    for (auto& t : plan.transfers)
    {
      if (t.amount == 0)
        continue;
      if (auto err = validateTransfer(*catalog_, templ, t, reversal))
        return fail(PostResult::Invalid, "planner: " + *err);
      if (!states.count(t.from) || !states.count(t.to))
      {
        return fail(PostResult::Invalid, "planner used an undeclared account");
      }
      transfers.push_back(std::move(t));
    }
    for (auto& k : plan.closeAfter)
    {
      if (!states.count(k))
        return fail(PostResult::Invalid, "planner closes an undeclared account");
      closeAfter.push_back(std::move(k));
    }
  }
  if (transfers.empty())
  {
    if (!spec.planner)
      return fail(PostResult::Invalid, "nothing to post");
    // Nothing moves. Accounts the entry would close are closed if they are empty: no entry is
    // written, but the call commits (e.g. a tournament whose pool is already empty).
    PostOutcome none = fail(PostResult::NothingToPost, "the balances leave nothing to move");
    for (const auto& key : closeAfter)
    {
      const auto& st = states.at(key);
      if (st.balance != 0)
        return fail(PostResult::PreconditionFailed, "account to close would keep a balance: " + key.toString());
      if (st.open && std::find(none.closed.begin(), none.closed.end(), key) == none.closed.end())
      {
        tx.closeAccount(ids.at(key));
        none.closed.push_back(key);
      }
    }
    return none;
  }

  // 4. Compute the effect: postings with seq and balance_after, per account in transfer order.
  struct Working
  {
    AccountId id;
    Amount balance;
    Seq seq;
    Seq originalSeq;
  };
  std::map<AccountKey, Working> work;
  auto touch = [&](const AccountKey& key) -> Working&
  {
    auto it = work.find(key);
    if (it != work.end())
      return it->second;
    const auto& s = states.at(key);
    return work.emplace(key, Working{ s.id, s.balance, s.seq, s.seq }).first->second;
  };
  for (const auto& t : transfers)
  {
    if (!states.at(t.from).open)
      return fail(PostResult::AccountClosed, "ledger account closed: " + t.from.toString());
    if (!states.at(t.to).open)
      return fail(PostResult::AccountClosed, "ledger account closed: " + t.to.toString());
  }

  std::vector<PostingRecord> postings;
  postings.reserve(transfers.size() * 2);
  for (const auto& t : transfers)
  {
    Working& from = touch(t.from);
    Working& to   = touch(t.to);
    if (__builtin_sub_overflow(from.balance, t.amount, &from.balance) || __builtin_add_overflow(to.balance, t.amount, &to.balance))
    {
      return fail(PostResult::Invalid, "balance overflow");
    }
    // Every posting, not just the final balance: the reconciler checks each balance_after (I4), so
    // a template that dips an account below zero inside the entry is refused here.
    if (from.balance < 0 && !catalog_->accountType(t.from.type)->allowNegative)
    {
      return fail(PostResult::InsufficientFunds, "insufficient funds on " + catalog_->accountType(t.from.type)->code + " (" + t.from.toString() + ")");
    }
    postings.push_back(PostingRecord{ from.id, 0, 0, ++from.seq, -t.amount, from.balance });
    postings.push_back(PostingRecord{ to.id, 0, 0, ++to.seq, t.amount, to.balance });
  }

  for (const auto& [key, w] : work)
  {
    if (w.balance < 0 && !catalog_->accountType(key.type)->allowNegative)
    {
      return fail(PostResult::InsufficientFunds, "insufficient funds on " + catalog_->accountType(key.type)->code + " (" + key.toString() + ")");
    }
  }
  for (const auto& key : closeAfter)
  {
    auto it             = work.find(key);
    Amount finalBalance = it != work.end() ? it->second.balance : states.at(key).balance;
    if (finalBalance != 0)
    {
      return fail(PostResult::PreconditionFailed, "account to close would keep a balance: " + key.toString());
    }
  }

  // 5. Write: entry, links, transfers, postings, account balances.
  NewJournalEntry row{ spec.templ, spec.reason, spec.service, spec.idempotencyKey, hash, spec.metadataJson, reverses, spec.actor, spec.comment };
  JournalEntryId entryId = 0;
  try
  {
    entryId = tx.insertEntry(row);
  }
  catch (const DuplicateEntryError&)
  {
    if (spec.idempotencyKey)
    {
      auto idem = checkIdempotency(tx, spec.idempotencyKey, hash);
      if (idem.result != PostResult::Invalid)
        return idem;
    }
    if (reverses)
    {
      if (auto rev = tx.findReversalOf(*reverses))
        return existing(PostResult::AlreadyPosted, *rev);
    }
    throw;
  }
  if (!spec.links.empty())
    tx.insertLinks(entryId, spec.links);

  PostOutcome out;
  out.result  = PostResult::Posted;
  out.entryId = entryId;
  for (std::size_t i = 0; i < transfers.size(); ++i)
  {
    const auto& t              = transfers[i];
    AccountId fromId           = ids.at(t.from);
    AccountId toId             = ids.at(t.to);
    TransferId tid             = tx.insertTransfer(entryId, fromId, toId, t.amount, t.groupRef);
    postings[2 * i].transferId = postings[2 * i + 1].transferId = tid;
    postings[2 * i].entryId = postings[2 * i + 1].entryId = entryId;
    out.transfers.push_back(PostedTransfer{ tid, t.from, t.to, fromId, toId, t.amount, t.groupRef });
  }
  tx.insertPostings(postings);

  for (const auto& [key, w] : work)
  {
    if (!tx.updateAccount(w.id, w.balance, w.seq, w.originalSeq))
    {
      throw ConcurrencyViolation("seq guard failed on ledger account " + std::to_string(w.id));
    }
    out.balances.emplace(key, w.balance);
  }
  std::set<AccountId> closed;
  for (const auto& key : closeAfter)
  {
    AccountId id = ids.at(key);
    if (closed.insert(id).second)
      tx.closeAccount(id);
  }
  return out;
}

PostResult Ledger::closeAccount(const AccountKey& key)
{
  std::optional<AccountRecord> found;
  try
  {
    found = storage_->findAccount(key);
  }
  catch (const StorageError&)
  {
    return PostResult::Unavailable;
  }
  if (!found)
    return PostResult::PreconditionFailed;
  PostOutcome out = withRetries(
    [&](StorageTx& tx)
    {
      auto states = tx.lockAccounts({ found->id });
      PostOutcome o;
      if (!states[0].open)
      {
        o.result = PostResult::AlreadyPosted;
        return o;
      }
      if (states[0].balance != 0)
      {
        o.result = PostResult::PreconditionFailed;
        return o;
      }
      tx.closeAccount(found->id);
      o.result = PostResult::Posted;
      return o;
    });
  return out.result;
}

Amount Ledger::balanceOf(const AccountKey& key) const
{
  auto acc = storage_->findAccount(key);
  return acc ? acc->balance : 0;
}

std::optional<AccountBalance> Ledger::account(const AccountKey& key) const
{
  auto acc = storage_->findAccount(key);
  if (!acc)
    return std::nullopt;
  return AccountBalance{ acc->id, acc->key, acc->balance, acc->open };
}

std::vector<AccountBalance> Ledger::balancesOf(OwnerKindId ownerKind, OwnerId owner, std::optional<Unit> unit) const
{
  std::vector<AccountTypeId> types;
  for (const auto& [id, def] : catalog_->accountTypes())
  {
    if (def.ownerKind == ownerKind)
      types.push_back(id);
  }
  std::vector<AccountBalance> out;
  if (types.empty())
    return out;
  for (const auto& acc : storage_->accountsOfOwner(owner, types))
  {
    if (unit && acc.key.unit != *unit)
      continue;
    out.push_back(AccountBalance{ acc.id, acc.key, acc.balance, acc.open });
  }
  return out;
}

std::optional<JournalEntryId> Ledger::latestEntryOf(OwnerId owner, AccountTypeId type, TemplateId templ) const
{
  std::vector<AccountId> ids;
  for (const auto& acc : storage_->accountsOfOwner(owner, { type }))
    ids.push_back(acc.id);
  return storage_->latestEntryOf(ids, templ);
}

std::optional<JournalEntryRecord> Ledger::entry(JournalEntryId id) const
{
  return storage_->entry(id);
}

std::vector<JournalEntryRecord> Ledger::entriesByLink(const Link& link) const
{
  std::vector<JournalEntryRecord> out;
  for (auto id : storage_->entriesByLink(link))
  {
    if (auto e = storage_->entry(id))
      out.push_back(std::move(*e));
  }
  return out;
}

const Catalog& Ledger::catalog() const
{
  return *catalog_;
}

} // namespace ledger
