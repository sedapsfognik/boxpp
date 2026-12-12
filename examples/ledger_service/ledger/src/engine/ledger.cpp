#include "ledger/engine/ledger.h"

#include "ledger/core/validation.h"
#include "ledger/storage/rows.h"

#include <algorithm>
#include <map>
#include <set>

#include <boxpp/safe.hpp>

namespace ledger
{

namespace
{

PostOutcome outcome(PostingResult result, std::string message = {}, JournalEntryId entryId = 0) noexcept
{
  return PostOutcome{
    .result  = result,
    .entryId = entryId,
    .message = std::move(message),
  };
}

// A storage failure inside a posting: a dead transaction is retried, anything else is Unavailable.
PostOutcome storageOutcome(const StorageFailure& f) noexcept
{
  return outcome(f.fault == StorageFault::Retryable ? PostingResult::RetryTransaction : PostingResult::Unavailable, f.message);
}

class LockedView final : public BalanceView
{
public:
  explicit LockedView(const std::map<AccountKey, AccountState>& states) noexcept : states_(states)
  {
  }

  Amount balance(const AccountKey& key) const noexcept override
  {
    const auto* const s = get(key);
    return s ? s->balance : 0;
  }

  bool isOpen(const AccountKey& key) const noexcept override
  {
    const auto* const s = get(key);
    return s && s->open;
  }

  // The first key the planner read without declaring it.
  const std::optional<std::string>& misuse() const noexcept
  {
    return misuse_;
  }

private:
  const AccountState* get(const AccountKey& key) const noexcept
  {
    const auto it = states_.find(key);
    if (it != states_.end())
    {
      return &it->second;
    }
    if (!misuse_)
    {
      misuse_ = "planner read an undeclared account: " + key.toString();
    }
    return nullptr;
  }

  const std::map<AccountKey, AccountState>& states_;
  mutable std::optional<std::string> misuse_;
};

// AlreadyPosted / IdempotencyConflict for a key used before, nullopt when it's new.
StorageResult<std::optional<PostOutcome>> checkIdempotency(StorageTx& tx, const std::string& key, const std::string& hash) noexcept
{
  using R          = StorageResult<std::optional<PostOutcome>>;
  const auto found = tx.findByIdempotencyKey(key);
  if (!found.ok())
  {
    return R::fail(*found.failure);
  }
  if (!found.value)
  {
    return R::of(std::nullopt);
  }
  const JournalEntryId id = found.value->id().value();
  return R::of(found.value->request_hash().value() != hash
                 ? outcome(PostingResult::IdempotencyConflict, "idempotency key " + key + " was used for a different request", id)
                 : outcome(PostingResult::AlreadyPosted, {}, id));
}

// The answer to a request that was posted before (by key, or as the reversal of `reverses`), or
// nullopt.
StorageResult<std::optional<PostOutcome>>
postedBefore(StorageTx& tx, const std::optional<std::string>& key, const std::string& hash, std::optional<JournalEntryId> reverses) noexcept
{
  using R = StorageResult<std::optional<PostOutcome>>;
  if (key)
  {
    const auto idem = checkIdempotency(tx, *key, hash);
    if (!idem.ok() || idem.value)
    {
      return idem;
    }
  }
  if (reverses)
  {
    const auto rev = tx.findReversalOf(*reverses);
    if (!rev.ok())
    {
      return R::fail(*rev.failure);
    }
    if (rev.value)
    {
      return R::of(outcome(PostingResult::AlreadyPosted, {}, *rev.value));
    }
  }
  return R::of(std::nullopt);
}

std::string notReady(const std::shared_ptr<const Catalog>& catalog) noexcept
{
  if (!catalog)
  {
    return "the ledger has no catalog";
  }
  if (!catalog->ok())
  {
    const auto* const first = boxpp::firstOf(catalog->errors());
    return "the ledger's catalog has errors: " + (first ? *first : std::string("(none listed)"));
  }
  return "the ledger has no storage";
}

template<class T>
ReadResult<T> notReadyRead(const std::shared_ptr<const Catalog>& catalog) noexcept
{
  return ReadResult<T>::fail(StorageFault::Failed, notReady(catalog));
}

bool isOpenRow(const AccountRow& row) noexcept
{
  return row.status() == ledger_api::AccountStatus::Open;
}

// The engine's working state of a locked account, or nullopt for a missing row.
std::optional<AccountState> stateOf(const AccountRow::CPtr& row) noexcept
{
  if (!row)
  {
    return std::nullopt;
  }
  return AccountState{
    .id      = row->id().value(),
    .balance = row->balance().value(),
    .seq     = row->seq().value(),
    .open    = isOpenRow(*row),
    .exists  = true,
  };
}

// A stored account as the ledger's reads answer it, or nullopt for a missing row or one without
// a money config.
std::optional<AccountBalance> balanceOfRow(const AccountRow::CPtr& row) noexcept
{
  if (!row)
  {
    return std::nullopt;
  }
  const auto key = rows::key(*row);
  if (!key)
  {
    return std::nullopt;
  }
  return AccountBalance{
    .id      = row->id().value(),
    .key     = *key,
    .balance = row->balance().value(),
    .open    = isOpenRow(*row),
  };
}

template<class T>
std::optional<typename T::value_type> plainOf(const std::optional<T>& v) noexcept
{
  return v ? std::optional<typename T::value_type>(v->value()) : std::nullopt;
}

// A row the storage handed out that the engine can't read (a null model, an account without a
// money config): the storage broke its contract.
template<class T>
ReadResult<T> unreadable(const std::string& what) noexcept
{
  return ReadResult<T>::fail(StorageFault::Corrupt, what);
}

// The value under `key`, or nullptr.
template<class Map>
const typename Map::mapped_type* lookup(const Map& map, const typename Map::key_type& key) noexcept
{
  const auto it = map.find(key);
  return it != map.end() ? &it->second : nullptr;
}

} // namespace

Ledger::Ledger(std::shared_ptr<const Catalog> catalog, std::shared_ptr<Storage> storage, LedgerOptions options) noexcept
  : catalog_(std::move(catalog))
  , storage_(std::move(storage))
  , options_(options)
{
}

bool Ledger::ready() const noexcept
{
  return catalog_ && storage_ && catalog_->ok();
}

const Catalog& Ledger::catalog() const noexcept
{
  return *catalog_;
}

// The self-contained calls (post, reverse, closeAccount): a dead transaction is retried up to
// maxRetries times; a database that fails, or stays busy through every retry, is Unavailable.
template<class Fn>
PostOutcome Ledger::withRetries(Fn&& fn) noexcept
{
  if (!ready())
  {
    return outcome(PostingResult::Invalid, notReady(catalog_));
  }
  const auto exhausted = [&](const std::string& why)
  {
    return outcome(PostingResult::Unavailable, "the database stayed busy through " + std::to_string(options_.maxRetries) + " attempts: " + why);
  };
  for (std::uint32_t attempt = 1;; ++attempt)
  {
    const bool lastAttempt = attempt >= options_.maxRetries;
    auto began             = storage_->begin();
    if (!began.ok())
    {
      if (began.failure->fault != StorageFault::Retryable)
      {
        return storageOutcome(*began.failure);
      }
      if (lastAttempt)
      {
        return exhausted(began.failure->message);
      }
      continue;
    }
    StorageTx& tx         = *began.value;
    const PostOutcome out = fn(tx);
    if (out.result == PostingResult::RetryTransaction)
    {
      tx.rollback(); // the transaction is dead; a failed rollback changes nothing
      if (lastAttempt)
      {
        return exhausted(out.message);
      }
      continue;
    }
    if (out.result != PostingResult::Posted && out.closed.empty())
    {
      tx.rollback();
      return out;
    }
    const auto committed = tx.commit();
    if (!committed)
    {
      return out;
    }
    if (committed->fault != StorageFault::Retryable)
    {
      return storageOutcome(*committed);
    }
    if (lastAttempt)
    {
      return exhausted(committed->message);
    }
  }
}

PostOutcome Ledger::post(const JournalEntrySpec& spec) noexcept
{
  return withRetries(
    [&](StorageTx& tx)
    {
      return postCore(tx, spec, false, std::nullopt);
    });
}

PostOutcome Ledger::post(const Result<JournalEntrySpec>& spec) noexcept
{
  return spec.ok() ? post(*spec.value) : outcome(PostingResult::Invalid, spec.error);
}

PostOutcome Ledger::postInTransaction(StorageTx& tx, const JournalEntrySpec& spec) noexcept
{
  return ready() ? postCore(tx, spec, false, std::nullopt) : outcome(PostingResult::Invalid, notReady(catalog_));
}

PostOutcome Ledger::reverse(
  JournalEntryId id, UpdateBalanceReason reason, const std::string& service, std::optional<std::string> actor, std::optional<std::string> comment) noexcept
{
  return withRetries(
    [&](StorageTx& tx)
    {
      return buildAndPostReversal(tx, id, reason, service, actor, comment);
    });
}

PostOutcome Ledger::reverseInTransaction(StorageTx& tx,
                                         JournalEntryId id,
                                         UpdateBalanceReason reason,
                                         const std::string& service,
                                         std::optional<std::string> actor,
                                         std::optional<std::string> comment) noexcept
{
  return ready() ? buildAndPostReversal(tx, id, reason, service, std::move(actor), std::move(comment)) : outcome(PostingResult::Invalid, notReady(catalog_));
}

PostOutcome Ledger::buildAndPostReversal(StorageTx& tx,
                                         JournalEntryId id,
                                         UpdateBalanceReason reason,
                                         const std::string& service,
                                         std::optional<std::string> actor,
                                         std::optional<std::string> comment) noexcept
{
  const auto loaded = tx.loadEntry(id);
  if (!loaded.ok())
  {
    return storageOutcome(*loaded.failure);
  }
  if (!loaded.value)
  {
    return outcome(PostingResult::Invalid, "no journal entry " + std::to_string(id));
  }
  const StoredEntry& original = *loaded.value;
  if (original.reverses())
  {
    return outcome(PostingResult::Invalid, "a reversal can't be reversed");
  }

  std::map<AccountId, AccountKey> keys;
  std::vector<TransferSpec> transfers;
  for (const auto& t : original.transfers())
  {
    const AccountId fromId = t.from_account_id().value();
    const AccountId toId   = t.to_account_id().value();
    for (const AccountId aid : {fromId, toId})
    {
      if (keys.count(aid))
      {
        continue;
      }
      const auto acc = tx.loadAccount(aid);
      if (!acc.ok())
      {
        return storageOutcome(*acc.failure);
      }
      if (!acc.value)
      {
        return outcome(PostingResult::Unavailable, "journal entry " + std::to_string(id) + " references a missing account " + std::to_string(aid));
      }
      const auto key = rows::key(*acc.value);
      if (!key)
      {
        return outcome(PostingResult::Unavailable, "ledger account " + std::to_string(aid) + " has no money config");
      }
      keys.emplace(aid, *key);
    }
    const auto* const from = lookup(keys, toId);
    const auto* const to   = lookup(keys, fromId);
    if (!from || !to)
    {
      return outcome(PostingResult::Unavailable, "journal entry " + std::to_string(id) + ": an account of its transfers wasn't loaded");
    }
    transfers.push_back(TransferSpec{
      .from     = *from,
      .to       = *to,
      .amount   = t.amount().value(),
      .groupRef = plainOf(t.group_ref()),
    });
  }
  const auto links = [&]
  {
    std::vector<Link> all;
    all.reserve(original.links().size());
    for (const auto& l : original.links())
    {
      all.push_back(Link{
        .type = l.type(),
        .ref  = l.ref().value(),
      });
    }
    return all;
  }();
  const JournalEntrySpec spec{
    .templ =
      TemplateRef{
        .id      = original.journal_template(),
        .version = original.template_version().value(),
      },
    .reason         = reason,
    .service        = service,
    .idempotencyKey = "reverse:" + std::to_string(id),
    .links          = links,
    .actor          = std::move(actor),
    .comment        = std::move(comment),
    .transfers      = std::move(transfers),
  };
  return postCore(tx, spec, true, id);
}

namespace
{
Link actedOnLink(JournalEntryId id) noexcept
{
  return Link{
    .type = LinkType::JournalEntry,
    .ref  = std::to_string(id),
  };
}

// The refusal for an entry this one may not act on, or nullopt.
std::optional<PostOutcome> checkActedOn(StorageTx& tx, const JournalEntrySpec& spec, std::optional<JournalEntryId> reverses) noexcept
{
  if (reverses)
  {
    const auto actors = tx.entriesWithLink(actedOnLink(*reverses));
    if (!actors.ok())
    {
      return storageOutcome(*actors.failure);
    }
    if (const auto* const actor = boxpp::firstOf(actors.value))
    {
      return outcome(PostingResult::PreconditionFailed,
                     "entry " + std::to_string(*reverses) + " was acted on by entry " + std::to_string(*actor) + " (a rollback): it can't be reversed");
    }
  }
  for (const auto id : spec.actsOn)
  {
    const auto target = tx.loadEntry(id);
    if (!target.ok())
    {
      return storageOutcome(*target.failure);
    }
    if (!target.value)
    {
      return outcome(PostingResult::Invalid, "no journal entry " + std::to_string(id) + " to act on");
    }
    const auto reversal = tx.findReversalOf(id);
    if (!reversal.ok())
    {
      return storageOutcome(*reversal.failure);
    }
    if (reversal.value)
    {
      return outcome(PostingResult::PreconditionFailed, "entry " + std::to_string(id) + " was reversed by entry " + std::to_string(*reversal.value));
    }
    const auto actors = tx.entriesWithLink(actedOnLink(id));
    if (!actors.ok())
    {
      return storageOutcome(*actors.failure);
    }
    if (const auto* const actor = boxpp::firstOf(actors.value))
    {
      return outcome(PostingResult::PreconditionFailed, "entry " + std::to_string(id) + " was already acted on by entry " + std::to_string(*actor));
    }
  }
  return std::nullopt;
}
} // namespace

PostOutcome Ledger::postCore(StorageTx& tx, const JournalEntrySpec& spec, bool reversal, std::optional<JournalEntryId> reverses) noexcept
{
  if (const auto err = validateSpec(*catalog_, spec, reversal))
  {
    return outcome(PostingResult::Invalid, *err);
  }
  const TemplateDef* const templ = catalog_->templ(spec.templ);
  if (!templ)
  {
    return outcome(PostingResult::Invalid, "unknown template");
  }
  const std::string hash = requestHash(spec);

  // 1. Resolve (or lazily create) every declared account, then lock them in ascending id order.
  std::set<AccountKey> declared(spec.reads.begin(), spec.reads.end());
  for (const auto& t : spec.transfers)
  {
    declared.insert(t.from);
    declared.insert(t.to);
  }
  declared.insert(spec.closeAfter.begin(), spec.closeAfter.end());

  std::map<AccountKey, AccountId> ids;
  for (const auto& key : declared)
  {
    const auto resolved = tx.resolveAccount(key);
    if (!resolved.ok())
    {
      return storageOutcome(*resolved.failure);
    }
    ids.emplace(key, resolved.value);
  }
  std::vector<AccountId> sorted;
  for (const auto& [key, id] : ids)
  {
    sorted.push_back(id);
  }
  std::sort(sorted.begin(), sorted.end());
  sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
  const auto locked = tx.lockAccounts(sorted);
  if (!locked.ok())
  {
    return storageOutcome(*locked.failure);
  }
  if (locked.value.size() != sorted.size())
  {
    return outcome(PostingResult::Unavailable, "lockAccounts returned the wrong number of rows");
  }
  std::map<AccountId, AccountState> byId;
  for (std::uint64_t i = 0; i < sorted.size(); ++i)
  {
    const auto* const id  = boxpp::elementAt(sorted, i);
    const auto* const row = boxpp::elementAt(locked.value, i);
    const auto state      = row ? stateOf(*row) : std::nullopt;
    if (!id || !state)
    {
      return outcome(PostingResult::Unavailable, "lockAccounts returned the wrong number of rows");
    }
    byId.emplace(*id, *state);
  }
  std::map<AccountKey, AccountState> states;
  for (const auto& [key, id] : ids)
  {
    const auto* const state = lookup(byId, id);
    if (!state)
    {
      return outcome(PostingResult::Unavailable, "lockAccounts didn't return ledger account " + std::to_string(id));
    }
    states.emplace(key, *state);
  }

  // 2. Idempotency, checked under the locks with a locking read so a concurrent twin is seen.
  if (const auto before = postedBefore(tx, spec.idempotencyKey, hash, reverses); !before.ok() || before.value)
  {
    return before.ok() ? *before.value : storageOutcome(*before.failure);
  }

  // 2b. Entries acted on (a rollback's targets) and reversals, also under the locks: a target that
  // was reversed or already acted on, or a reversal of an entry something acted on, would return
  // the same money twice.
  if (const auto refused = checkActedOn(tx, spec, reverses))
  {
    return *refused;
  }

  // 3. Planner: decisions on locked balances.
  std::vector<TransferSpec> transfers = spec.transfers;
  std::vector<AccountKey> closeAfter  = spec.closeAfter;
  if (spec.planner)
  {
    const LockedView view(states);
    const Plan plan = spec.planner(view);
    if (view.misuse())
    {
      return outcome(PostingResult::Invalid, *view.misuse());
    }
    if (plan.reject)
    {
      return outcome(PostingResult::PreconditionFailed, *plan.reject);
    }
    for (const auto& t : plan.transfers)
    {
      if (t.amount == 0)
      {
        continue;
      }
      if (const auto err = validateTransfer(*catalog_, *templ, t, reversal))
      {
        return outcome(PostingResult::Invalid, "planner: " + *err);
      }
      if (!states.count(t.from) || !states.count(t.to))
      {
        return outcome(PostingResult::Invalid, "planner used an undeclared account");
      }
      transfers.push_back(t);
    }
    for (const auto& k : plan.closeAfter)
    {
      if (!states.count(k))
      {
        return outcome(PostingResult::Invalid, "planner closes an undeclared account");
      }
      closeAfter.push_back(k);
    }
  }
  if (transfers.empty())
  {
    if (!spec.planner)
    {
      return outcome(PostingResult::Invalid, "nothing to post");
    }
    // Nothing moves. Accounts the entry would close are closed if they are empty: no entry is
    // written, but the call commits (e.g. a tournament whose pool is already empty).
    PostOutcome none = outcome(PostingResult::NothingToPost, "the balances leave nothing to move");
    for (const auto& key : closeAfter)
    {
      const auto* const st = lookup(states, key);
      const auto* const id = lookup(ids, key);
      if (!st || !id)
      {
        return outcome(PostingResult::Invalid, "closes an undeclared account: " + key.toString());
      }
      if (st->balance != 0)
      {
        return outcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + key.toString());
      }
      if (st->open && std::find(none.closed.begin(), none.closed.end(), key) == none.closed.end())
      {
        if (const auto f = tx.closeAccount(*id))
        {
          return storageOutcome(*f);
        }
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

  // Every account a transfer moves, from its locked state.
  std::map<AccountKey, Working> work;
  for (const auto& t : transfers)
  {
    for (const AccountKey* const key : {&t.from, &t.to})
    {
      const auto* const s = lookup(states, *key);
      if (!s)
      {
        return outcome(PostingResult::Invalid, "a transfer on an undeclared account: " + key->toString());
      }
      if (!s->open)
      {
        return outcome(PostingResult::AccountClosed, "ledger account closed: " + key->toString());
      }
      work.emplace(*key,
                   Working{
                     .id          = s->id,
                     .balance     = s->balance,
                     .seq         = s->seq,
                     .originalSeq = s->seq,
                   });
    }
  }

  std::vector<PostingRecord> postings;
  postings.reserve(transfers.size() * 2);
  for (const auto& t : transfers)
  {
    const auto fromIt = work.find(t.from);
    const auto toIt   = work.find(t.to);
    if (fromIt == work.end() || toIt == work.end())
    {
      return outcome(PostingResult::Invalid, "a transfer on an undeclared account");
    }
    Working& from = fromIt->second;
    Working& to   = toIt->second;
    if (__builtin_sub_overflow(from.balance, t.amount, &from.balance) || __builtin_add_overflow(to.balance, t.amount, &to.balance))
    {
      return outcome(PostingResult::Invalid, "balance overflow");
    }
    // Every posting, not just the final balance: the reconciler checks each balance_after (I4), so
    // a template that dips an account below zero inside the entry is refused here.
    const auto* const fromType = catalog_->accountType(t.from.type);
    if (!fromType)
    {
      return outcome(PostingResult::Invalid, "unknown account type: " + t.from.toString());
    }
    if (from.balance < 0 && !fromType->allowNegative)
    {
      return outcome(PostingResult::InsufficientFunds, "insufficient funds on " + fromType->code + " (" + t.from.toString() + ")");
    }
    postings.push_back(PostingRecord{
      .accountId    = from.id,
      .seq          = ++from.seq,
      .amount       = -t.amount,
      .balanceAfter = from.balance,
    });
    postings.push_back(PostingRecord{
      .accountId    = to.id,
      .seq          = ++to.seq,
      .amount       = t.amount,
      .balanceAfter = to.balance,
    });
  }

  for (const auto& [key, w] : work)
  {
    const auto* const type = catalog_->accountType(key.type);
    if (!type)
    {
      return outcome(PostingResult::Invalid, "unknown account type: " + key.toString());
    }
    if (w.balance < 0 && !type->allowNegative)
    {
      return outcome(PostingResult::InsufficientFunds, "insufficient funds on " + type->code + " (" + key.toString() + ")");
    }
  }
  for (const auto& key : closeAfter)
  {
    const auto* const moved = lookup(work, key);
    const auto* const state = lookup(states, key);
    if (!moved && !state)
    {
      return outcome(PostingResult::Invalid, "closes an undeclared account: " + key.toString());
    }
    const Amount finalBalance = moved ? moved->balance : state->balance;
    if (finalBalance != 0)
    {
      return outcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + key.toString());
    }
  }

  // 5. Write: entry, links, transfers, postings, account balances.
  // A value its row's model refuses (rows.h) is a refused posting (Invalid), not a storage call.
  const auto entryRow = rows::newEntry(NewJournalEntry{
    .templ          = spec.templ,
    .reason         = spec.reason,
    .service        = spec.service,
    .idempotencyKey = spec.idempotencyKey,
    .requestHash    = hash,
    .metadataJson   = spec.metadataJson,
    .reverses       = reverses,
    .actor          = spec.actor,
    .comment        = spec.comment,
  });
  if (!entryRow.value || !*entryRow.value)
  {
    return outcome(PostingResult::Invalid, entryRow.error.empty() ? "journal entry: no row" : entryRow.error);
  }
  const auto inserted = tx.insertEntry(**entryRow.value);
  if (!inserted.ok())
  {
    // A concurrent twin committed the same key (or reversal) first: answer as it did.
    if (inserted.failure->fault == StorageFault::Duplicate)
    {
      const auto before = postedBefore(tx, spec.idempotencyKey, hash, reverses);
      if (!before.ok())
      {
        return storageOutcome(*before.failure);
      }
      if (before.value)
      {
        return *before.value;
      }
    }
    return storageOutcome(*inserted.failure);
  }
  const JournalEntryId entryId = inserted.value;
  const auto links             = [&]
  {
    std::vector<Link> all = spec.links;
    for (const auto id : spec.actsOn)
    {
      all.push_back(actedOnLink(id));
    }
    return all;
  }();
  if (!links.empty())
  {
    if (const auto f = tx.insertLinks(entryId, links))
    {
      return storageOutcome(*f);
    }
  }

  PostOutcome out = outcome(PostingResult::Posted, {}, entryId);
  std::uint64_t i = 0; // transfer i made postings 2i (from) and 2i + 1 (to)
  for (const auto& t : transfers)
  {
    const auto* const fromId = lookup(ids, t.from);
    const auto* const toId   = lookup(ids, t.to);
    if (!fromId || !toId)
    {
      return outcome(PostingResult::Invalid, "a transfer on an undeclared account");
    }
    const auto transferRow = rows::newTransfer(TransferRecord{
      .id       = 0,
      .entryId  = entryId,
      .fromId   = *fromId,
      .toId     = *toId,
      .amount   = t.amount,
      .groupRef = t.groupRef,
    });
    if (!transferRow.value || !*transferRow.value)
    {
      return outcome(PostingResult::Invalid, transferRow.error.empty() ? "transfer: no row" : transferRow.error);
    }
    const auto tid = tx.insertTransfer(**transferRow.value);
    if (!tid.ok())
    {
      return storageOutcome(*tid.failure);
    }
    auto* const debit  = boxpp::elementAt(postings, 2 * i);
    auto* const credit = boxpp::elementAt(postings, 2 * i + 1);
    if (!debit || !credit)
    {
      return outcome(PostingResult::Invalid, "the postings are out of step with the transfers");
    }
    debit->transferId = credit->transferId = tid.value;
    debit->entryId = credit->entryId = entryId;
    out.transfers.push_back(PostedTransfer{
      .id       = tid.value,
      .from     = t.from,
      .to       = t.to,
      .fromId   = *fromId,
      .toId     = *toId,
      .amount   = t.amount,
      .groupRef = t.groupRef,
    });
    ++i;
  }
  const auto postingRows = rows::all<PostingRow::CPtr>(postings,
                                                       [](const PostingRecord& p) noexcept
                                                       {
                                                         return rows::posting(p);
                                                       });
  if (!postingRows.value)
  {
    return outcome(PostingResult::Invalid, postingRows.error);
  }
  if (const auto f = tx.insertPostings(*postingRows.value))
  {
    return storageOutcome(*f);
  }

  for (const auto& [key, w] : work)
  {
    const auto updated = tx.updateAccount(w.id, w.balance, w.seq, w.originalSeq);
    if (!updated.ok())
    {
      return storageOutcome(*updated.failure);
    }
    // The seq guard failed although we held the lock: something wrote around the engine. Never
    // retried silently.
    if (!updated.value)
    {
      return storageOutcome(storageFailure(StorageFault::ConcurrencyViolation, "seq guard failed on ledger account " + std::to_string(w.id)));
    }
    out.balances.emplace(key, w.balance);
  }
  std::set<AccountId> closed;
  for (const auto& key : closeAfter)
  {
    const auto* const id = lookup(ids, key);
    if (!id)
    {
      return outcome(PostingResult::Invalid, "closes an undeclared account: " + key.toString());
    }
    if (!closed.insert(*id).second)
    {
      continue;
    }
    if (const auto f = tx.closeAccount(*id))
    {
      return storageOutcome(*f);
    }
  }
  return out;
}

PostingResult Ledger::closeAccount(const AccountKey& key) noexcept
{
  if (!ready())
  {
    return PostingResult::Invalid;
  }
  const auto found = storage_->findAccount(key);
  if (!found.ok())
  {
    return PostingResult::Unavailable;
  }
  if (!found.value)
  {
    return PostingResult::PreconditionFailed;
  }
  const AccountId id = found.value->id().value();
  return withRetries(
           [&](StorageTx& tx)
           {
             const auto states = tx.lockAccounts({id});
             if (!states.ok())
             {
               return storageOutcome(*states.failure);
             }
             const auto* const row = boxpp::firstOf(states.value);
             if (states.value.size() != 1 || !row || !*row)
             {
               return outcome(PostingResult::Unavailable, "lockAccounts returned the wrong number of rows");
             }
             const AccountRow& state = **row;
             if (!isOpenRow(state))
             {
               return outcome(PostingResult::AlreadyPosted);
             }
             if (state.balance().value() != 0)
             {
               return outcome(PostingResult::PreconditionFailed);
             }
             if (const auto f = tx.closeAccount(id))
             {
               return storageOutcome(*f);
             }
             return outcome(PostingResult::Posted);
           })
    .result;
}

ReadResult<Amount> Ledger::balanceOf(const AccountKey& key) const noexcept
{
  if (!ready())
  {
    return notReadyRead<Amount>(catalog_);
  }
  const auto acc = storage_->findAccount(key);
  if (!acc.ok())
  {
    return ReadResult<Amount>::fail(*acc.failure);
  }
  return ReadResult<Amount>::of(acc.value ? acc.value->balance().value() : 0);
}

ReadResult<std::optional<AccountBalance>> Ledger::account(const AccountKey& key) const noexcept
{
  using R = ReadResult<std::optional<AccountBalance>>;
  if (!ready())
  {
    return notReadyRead<std::optional<AccountBalance>>(catalog_);
  }
  const auto acc = storage_->findAccount(key);
  if (!acc.ok())
  {
    return R::fail(*acc.failure);
  }
  if (!acc.value)
  {
    return R::of(std::nullopt);
  }
  const auto balance = balanceOfRow(acc.value);
  if (!balance)
  {
    return unreadable<std::optional<AccountBalance>>("account " + key.toString() + " has no money config");
  }
  return R::of(balance);
}

ReadResult<std::vector<AccountBalance>> Ledger::balancesOf(OwnerType ownerType, OwnerId owner, std::optional<Unit> unit) const noexcept
{
  using R = ReadResult<std::vector<AccountBalance>>;
  if (!ready())
  {
    return notReadyRead<std::vector<AccountBalance>>(catalog_);
  }
  std::vector<AccountType> types;
  for (const auto& [id, def] : catalog_->accountTypes())
  {
    if (def.ownerType == ownerType)
    {
      types.push_back(id);
    }
  }
  if (types.empty())
  {
    return R::of({});
  }
  const auto accounts = storage_->accountsOfOwner(owner, types);
  if (!accounts.ok())
  {
    return R::fail(*accounts.failure);
  }
  std::vector<AccountBalance> out;
  for (const auto& acc : accounts.value)
  {
    const auto balance = balanceOfRow(acc);
    if (!balance)
    {
      return unreadable<std::vector<AccountBalance>>("an account of owner " + std::to_string(owner) + " is missing or has no money config");
    }
    if (!unit || balance->key.unit == *unit)
    {
      out.push_back(*balance);
    }
  }
  return R::of(std::move(out));
}

ReadResult<std::optional<JournalEntryId>> Ledger::latestEntryOf(OwnerId owner, AccountType type, JournalTemplate templ) const noexcept
{
  using R = ReadResult<std::optional<JournalEntryId>>;
  if (!ready())
  {
    return notReadyRead<std::optional<JournalEntryId>>(catalog_);
  }
  const auto accounts = storage_->accountsOfOwner(owner, {type});
  if (!accounts.ok())
  {
    return R::fail(*accounts.failure);
  }
  std::vector<AccountId> ids;
  for (const auto& acc : accounts.value)
  {
    if (!acc)
    {
      return unreadable<std::optional<JournalEntryId>>("an account of owner " + std::to_string(owner) + " is missing");
    }
    ids.push_back(acc->id().value());
  }
  return storage_->latestEntryOf(ids, templ);
}

ReadResult<StoredEntry::CPtr> Ledger::entry(JournalEntryId id) const noexcept
{
  if (!ready())
  {
    return notReadyRead<StoredEntry::CPtr>(catalog_);
  }
  return storage_->entry(id);
}

ReadResult<std::vector<StoredEntry::CPtr>> Ledger::entriesByLink(const Link& link) const noexcept
{
  using R = ReadResult<std::vector<StoredEntry::CPtr>>;
  if (!ready())
  {
    return notReadyRead<std::vector<StoredEntry::CPtr>>(catalog_);
  }
  const auto ids = storage_->entriesByLink(link);
  if (!ids.ok())
  {
    return R::fail(*ids.failure);
  }
  std::vector<StoredEntry::CPtr> out;
  for (const auto id : ids.value)
  {
    const auto e = storage_->entry(id);
    if (!e.ok())
    {
      return R::fail(*e.failure);
    }
    if (e.value)
    {
      out.push_back(e.value);
    }
  }
  return R::of(std::move(out));
}

} // namespace ledger
