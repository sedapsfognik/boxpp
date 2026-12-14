#include "ledger/engine/Ledger.hpp"

#include "AccountBalanceValidator.hpp"
#include "AccountDataValidator.hpp"
#include "JournalEntryDraftValidator.hpp"
#include "JournalEntryLinkValidator.hpp"
#include "NewJournalEntryDataValidator.hpp"
#include "NewTransferDataValidator.hpp"
#include "PostedTransferValidator.hpp"
#include "PostingDataValidator.hpp"
#include "PostingLegDataValidator.hpp"
#include "PostingOutcomeValidator.hpp"
#include "TransferLineValidator.hpp"
#include "generated/cpp/types/LinkRef.hpp"
#include "generated/cpp/types/RequestHash.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/RequestHash.hpp"
#include "ledger/core/StableText.hpp"
#include "ledger/core/StorageFailures.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/core/TextForPeople.hpp"
#include "ledger/core/Validation.hpp"
#include "ledger/engine/detail/LockedView.hpp"

#include <algorithm>
#include <map>
#include <set>

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

namespace
{

// A posting's answer from its fields. One its model refuses (it can't: its parts are models
// already) is refused as Invalid, and nothing is committed.
PostingOutcome outcomeOf(const PostingOutcome::Fields& fields) noexcept
{
  const auto built = PostingOutcomeValidator::create(fields);
  if (built.model)
  {
    return *built.model;
  }
  return expectValid(PostingOutcomeValidator::create({
                       .result = PostingResult::Invalid,
                       .error  = asRefusal("the posting's outcome breaks its model: " + built.error.value_or("invalid")),
                     }),
                     "a refused posting");
}

// An answer without transfers or balances: a refusal with its words, or AlreadyPosted with the
// journal entry posted before.
PostingOutcome outcome(const PostingResult result, const std::string& why = {}, const std::optional<JournalEntryId>& journalEntryId = std::nullopt) noexcept
{
  return outcomeOf({
    .result           = result,
    .journal_entry_id = journalEntryId,
    .error            = why.empty() ? std::nullopt : std::optional<Refusal>(asRefusal(why)),
  });
}

// The words of an outcome (its refusal), or "".
std::string wordsOf(const PostingOutcome& answer) noexcept
{
  return answer.error() ? answer.error()->value() : std::string();
}

// A storage failure inside a posting: a dead transaction is retried, anything else is Unavailable.
PostingOutcome storageOutcome(const StorageFailure& failure) noexcept
{
  return outcome(failure.fault() == StorageFault::Retryable ? PostingResult::RetryTransaction : PostingResult::Unavailable, failure.message().value());
}

std::string idText(const JournalEntryId& id) noexcept
{
  return std::to_string(id.value());
}

std::string idText(const AccountId& id) noexcept
{
  return std::to_string(id.value());
}

// AlreadyPosted / IdempotencyConflict for a key used before, nullopt when it's new.
StorageResult<std::optional<PostingOutcome>> checkIdempotency(StorageTx& tx, const IdempotencyKey& key, const std::string& hash) noexcept
{
  const auto found         = tx.findByIdempotencyKey(key);
  const auto* const header = valueOf(found);
  if (!header)
  {
    return StorageResult<std::optional<PostingOutcome>>::fail(failureOf(found));
  }
  if (!*header)
  {
    return StorageResult<std::optional<PostingOutcome>>::of(std::nullopt);
  }
  const JournalEntryHeaderData& before = **header;
  return StorageResult<std::optional<PostingOutcome>>::of(
    before.request_hash().value() != hash
      ? outcome(PostingResult::IdempotencyConflict, "idempotency key " + key.value() + " was used for a different request", before.id())
      : outcome(PostingResult::AlreadyPosted, {}, before.id()));
}

// The answer to a request that was posted before (by key, or as the reversal of `reverses`), or
// nullopt.
StorageResult<std::optional<PostingOutcome>>
postedBefore(StorageTx& tx, const std::optional<IdempotencyKey>& key, const std::string& hash, const std::optional<JournalEntryId>& reverses) noexcept
{
  if (key)
  {
    const auto idempotent  = checkIdempotency(tx, *key, hash);
    const auto* const seen = valueOf(idempotent);
    if (!seen || *seen)
    {
      return idempotent;
    }
  }
  if (reverses)
  {
    const auto reversal        = tx.findReversalOf(*reverses);
    const auto* const reversed = valueOf(reversal);
    if (!reversed)
    {
      return StorageResult<std::optional<PostingOutcome>>::fail(failureOf(reversal));
    }
    if (*reversed)
    {
      return StorageResult<std::optional<PostingOutcome>>::of(outcome(PostingResult::AlreadyPosted, {}, **reversed));
    }
  }
  return StorageResult<std::optional<PostingOutcome>>::of(std::nullopt);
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

// The answer of a self-contained call whose database stayed busy through every attempt.
PostingOutcome exhausted(const std::uint32_t maxRetries, const std::string& why) noexcept
{
  return outcome(PostingResult::Unavailable, "the database stayed busy through " + std::to_string(maxRetries) + " attempts: " + why);
}

// The link from a journal entry to one it acts on (a rollback's target).
Result<JournalEntryLink> actedOnLink(const JournalEntryId& id) noexcept
{
  const auto ref = asResult(ledger_api::LinkRef::create(idText(id)));
  if (!ref.value)
  {
    return Result<JournalEntryLink>::fail("journal entry link: " + ref.error);
  }
  return asResult(JournalEntryLinkValidator::create({
    .type_id = LinkType::JournalEntry,
    .ref     = *ref.value,
  }));
}

// The journal entries that acted on `id`, or the outcome that ends the posting.
StorageResult<std::vector<JournalEntryId>> actorsOf(StorageTx& tx, const JournalEntryId& id) noexcept
{
  const auto link = actedOnLink(id);
  if (!link.value)
  {
    return StorageResult<std::vector<JournalEntryId>>::fail(StorageFault::Failed, link.error);
  }
  return tx.journalEntriesWithLink(*link.value);
}

// The refusal for a journal entry this one may not act on, or nullopt.
std::optional<PostingOutcome> checkActedOn(StorageTx& tx, const JournalEntrySpec& spec, const std::optional<JournalEntryId>& reverses) noexcept
{
  if (reverses)
  {
    const auto actors       = actorsOf(tx, *reverses);
    const auto* const found = valueOf(actors);
    if (!found)
    {
      return storageOutcome(failureOf(actors));
    }
    if (const auto* const actor = boxpp::firstOf(*found))
    {
      return outcome(PostingResult::PreconditionFailed,
                     "journal entry " + idText(*reverses) + " was acted on by journal entry " + idText(*actor) + " (a rollback): it can't be reversed");
    }
  }
  for (const auto& id : spec.acts_on())
  {
    const auto target        = tx.loadJournalEntry(id);
    const auto* const loaded = valueOf(target);
    if (!loaded)
    {
      return storageOutcome(failureOf(target));
    }
    if (!*loaded)
    {
      return outcome(PostingResult::Invalid, "no journal entry " + idText(id) + " to act on");
    }
    const auto reversal        = tx.findReversalOf(id);
    const auto* const reversed = valueOf(reversal);
    if (!reversed)
    {
      return storageOutcome(failureOf(reversal));
    }
    if (*reversed)
    {
      return outcome(PostingResult::PreconditionFailed, "journal entry " + idText(id) + " was reversed by journal entry " + idText(**reversed));
    }
    const auto actors       = actorsOf(tx, id);
    const auto* const found = valueOf(actors);
    if (!found)
    {
      return storageOutcome(failureOf(actors));
    }
    if (const auto* const actor = boxpp::firstOf(*found))
    {
      return outcome(PostingResult::PreconditionFailed, "journal entry " + idText(id) + " was already acted on by journal entry " + idText(*actor));
    }
  }
  return std::nullopt;
}

// The account after `delta` moved on it: its balance, and its seq one further.
Result<AccountData> moved(const AccountData& account, const Amount delta) noexcept
{
  const auto balance = checked::add(account.balance().value(), delta);
  if (!balance)
  {
    return Result<AccountData>::fail("balance overflow");
  }
  const auto held    = asResult(Cents::create(*balance));
  const auto version = asResult(Seq::create(account.seq().value() + 1));
  if (!held.value || !version.value)
  {
    return Result<AccountData>::fail("ledger account " + idText(account.id()) + ": " + (held.value ? version.error : held.error));
  }
  auto changed    = account.fields();
  changed.balance = *held.value;
  changed.seq     = *version.value;
  return asResult(AccountDataValidator::create(changed));
}

// One side of a transfer, on the account as it is after it.
Result<PostingLegData> legOf(const AccountData& after, const Amount amount) noexcept
{
  const auto signedAmount = asResult(NonZeroCents::create(amount));
  if (!signedAmount.value)
  {
    return Result<PostingLegData>::fail("posting on ledger account " + idText(after.id()) + ": " + signedAmount.error);
  }
  return asResult(PostingLegDataValidator::create({
    .account_id    = after.id(),
    .seq           = after.seq(),
    .amount        = *signedAmount.value,
    .balance_after = after.balance(),
  }));
}

// An account's balance as an answer shows it, Closed when the journal entry closed it.
AccountBalance balanceOfAccount(const AccountData& account, const bool closed) noexcept
{
  const AccountBalance balance = AccountDataValidator::toAccountBalance(account);
  if (!closed)
  {
    return balance;
  }
  auto changed      = balance.fields();
  changed.status_id = AccountStatus::Closed;
  return expectValid(AccountBalanceValidator::create(changed), "a closed account's balance");
}

// Whether an account is measured in `moneyConfig` (its money type and currency).
bool inMoneyConfig(const AccountData& account, const MoneyConfig& moneyConfig) noexcept
{
  return account.money_type_id() == moneyConfig.money_type_id() && account.currency_id() == moneyConfig.currency_id();
}

} // namespace

Ledger::Ledger(std::shared_ptr<const Catalog> catalog, std::shared_ptr<Storage> storage, LedgerOptions options) noexcept
  : catalog_(std::move(catalog))
  , storage_(std::move(storage))
  , options_(std::move(options))
{
}

bool Ledger::ready() const noexcept
{
  return catalog_ && storage_ && catalog_->ok();
}

const Catalog& Ledger::catalog() const noexcept
{
  if (!catalog_)
  {
    boxpp::fatal("Ledger::catalog() on a ledger without a catalog");
  }
  return *catalog_;
}

const LedgerOptions& Ledger::options() const noexcept
{
  return options_;
}

Storage* Ledger::storage() const noexcept
{
  return ready() ? storage_.get() : nullptr;
}

// A dead transaction is retried up to max_retries times; a database that fails, or stays busy
// through every retry, is Unavailable.
PostingOutcome Ledger::withRetries(const std::function<PostingOutcome(StorageTx&)>& postOnce) noexcept
{
  Storage* const storage = this->storage();
  if (!storage)
  {
    return outcome(PostingResult::Invalid, notReady(catalog_));
  }
  const std::uint32_t maxRetries = options_.max_retries();
  for (std::uint32_t attempt = 1;; ++attempt)
  {
    const bool lastAttempt   = attempt >= maxRetries;
    const auto began         = storage->begin();
    const auto* const opened = valueOf(began);
    StorageTx* const tx      = opened ? opened->get() : nullptr;
    if (!tx)
    {
      const StorageFailure failure = failureOf(began);
      if (failure.fault() != StorageFault::Retryable)
      {
        return storageOutcome(failure);
      }
      if (lastAttempt)
      {
        return exhausted(maxRetries, failure.message().value());
      }
      continue;
    }
    const PostingOutcome answer = postOnce(*tx);
    if (answer.result() == PostingResult::RetryTransaction)
    {
      tx->rollback(); // the transaction is dead; a failed rollback changes nothing
      if (lastAttempt)
      {
        return exhausted(maxRetries, wordsOf(answer));
      }
      continue;
    }
    if (answer.result() != PostingResult::Posted && answer.closed().empty())
    {
      tx->rollback();
      return answer;
    }
    const auto committed = tx->commit();
    if (!committed)
    {
      return answer;
    }
    if (committed->fault() != StorageFault::Retryable)
    {
      return storageOutcome(*committed);
    }
    if (lastAttempt)
    {
      return exhausted(maxRetries, committed->message().value());
    }
  }
}

PostingOutcome Ledger::post(const JournalEntrySpec& spec) noexcept
{
  return withRetries(
    [this, &spec](StorageTx& tx) noexcept
    {
      return postCore(tx, spec, std::nullopt);
    });
}

PostingOutcome Ledger::post(const Result<JournalEntrySpec>& spec) noexcept
{
  return spec.value ? post(*spec.value) : outcome(PostingResult::Invalid, spec.error);
}

PostingOutcome Ledger::postInTransaction(StorageTx& tx, const JournalEntrySpec& spec) noexcept
{
  return ready() ? postCore(tx, spec, std::nullopt) : outcome(PostingResult::Invalid, notReady(catalog_));
}

PostingOutcome
Ledger::reverse(const JournalEntryId& id, const UpdateBalanceReason reason, const std::optional<Actor>& actor, const std::optional<Comment>& comment) noexcept
{
  return withRetries(
    [&](StorageTx& tx) noexcept
    {
      return postReversal(tx, id, reason, actor, comment);
    });
}

PostingOutcome Ledger::reverseInTransaction(
  StorageTx& tx, const JournalEntryId& id, const UpdateBalanceReason reason, const std::optional<Actor>& actor, const std::optional<Comment>& comment) noexcept
{
  return ready() ? postReversal(tx, id, reason, actor, comment) : outcome(PostingResult::Invalid, notReady(catalog_));
}

PostingOutcome Ledger::postReversal(
  StorageTx& tx, const JournalEntryId& id, const UpdateBalanceReason reason, const std::optional<Actor>& actor, const std::optional<Comment>& comment) noexcept
{
  const auto loaded       = tx.loadJournalEntry(id);
  const auto* const found = valueOf(loaded);
  if (!found)
  {
    return storageOutcome(failureOf(loaded));
  }
  if (!*found)
  {
    return outcome(PostingResult::Invalid, "no journal entry " + idText(id));
  }
  const JournalEntryData& original = **found;
  if (original.reverses_journal_entry_id())
  {
    return outcome(PostingResult::Invalid, "a reversal can't be reversed");
  }

  std::map<AccountId, Account> accounts;
  std::vector<TransferLine> transfers;
  for (const auto& storedTransfer : original.transfers())
  {
    for (const AccountId& accountId : {storedTransfer.from_account_id(), storedTransfer.to_account_id()})
    {
      if (accounts.find(accountId) != accounts.end())
      {
        continue;
      }
      const auto read       = tx.loadAccount(accountId);
      const auto* const row = valueOf(read);
      if (!row)
      {
        return storageOutcome(failureOf(read));
      }
      if (!*row)
      {
        return outcome(PostingResult::Unavailable, "journal entry " + idText(id) + " references a missing account " + idText(accountId));
      }
      accounts.emplace(accountId, AccountDataValidator::toAccount(**row));
    }
    const auto* const from = boxpp::valueAt(accounts, storedTransfer.to_account_id());
    const auto* const to   = boxpp::valueAt(accounts, storedTransfer.from_account_id());
    if (!from || !to)
    {
      return outcome(PostingResult::Unavailable, "journal entry " + idText(id) + ": an account of its transfers wasn't loaded");
    }
    const auto mirrored = asResult(TransferLineValidator::create({
      .from      = *from,
      .to        = *to,
      .amount    = storedTransfer.amount(),
      .group_ref = storedTransfer.group_ref(),
    }));
    if (!mirrored.value)
    {
      return outcome(PostingResult::Invalid, "journal entry " + idText(id) + ": " + mirrored.error);
    }
    transfers.push_back(*mirrored.value);
  }
  const auto key = asResult(IdempotencyKey::create("reverse:" + idText(id)));
  if (!key.value)
  {
    return outcome(PostingResult::Invalid, "reversal: " + key.error);
  }
  const auto draft = asResult(JournalEntryDraftValidator::create({
    .template_id      = original.template_id(),
    .template_version = original.template_version(),
    .reason_id        = reason,
    .idempotency_key  = *key.value,
    .actor            = actor,
    .comment          = comment,
    .links            = original.links(),
    .transfers        = std::move(transfers),
  }));
  if (!draft.value)
  {
    return outcome(PostingResult::Invalid, "reversal: " + draft.error);
  }
  return postCore(tx, JournalEntrySpec(*draft.value), id);
}

PostingOutcome Ledger::postCore(StorageTx& tx, const JournalEntrySpec& spec, const std::optional<JournalEntryId>& reverses) noexcept
{
  const Catalog* const catalog = ready() ? catalog_.get() : nullptr;
  if (!catalog)
  {
    return outcome(PostingResult::Invalid, notReady(catalog_));
  }
  const bool reversal        = reverses.has_value();
  const ServiceName& service = options_.service();
  if (const auto error = validateSpec(*catalog, spec, service, reversal))
  {
    return outcome(PostingResult::Invalid, *error);
  }
  const TemplateDef* const templateDef = catalog->templateDef(JournalEntryDraftValidator::toJournalTemplateRef(spec));
  if (!templateDef)
  {
    return outcome(PostingResult::Invalid, "unknown template");
  }
  const std::string hash = requestHash(spec, service);

  // 1. Resolve (or lazily create) every declared account, then lock them in ascending id order.
  std::set<Account> declared(spec.reads().begin(), spec.reads().end());
  for (const auto& transferLine : spec.transfers())
  {
    declared.insert(transferLine.from());
    declared.insert(transferLine.to());
  }
  declared.insert(spec.close_after().begin(), spec.close_after().end());

  std::map<Account, AccountId> ids;
  for (const auto& account : declared)
  {
    const auto resolved  = tx.resolveAccount(account);
    const auto* const id = valueOf(resolved);
    if (!id)
    {
      return storageOutcome(failureOf(resolved));
    }
    ids.emplace(account, *id);
  }
  std::vector<AccountId> sorted;
  sorted.reserve(ids.size());
  for (const auto& [account, id] : ids)
  {
    sorted.push_back(id);
  }
  std::sort(sorted.begin(), sorted.end());
  sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
  const auto locked            = tx.lockAccounts(sorted);
  const auto* const lockedRows = valueOf(locked);
  if (!lockedRows)
  {
    return storageOutcome(failureOf(locked));
  }
  if (lockedRows->size() != sorted.size())
  {
    return outcome(PostingResult::Unavailable, "lockAccounts returned the wrong number of rows");
  }
  std::map<AccountId, AccountData> byId;
  for (const auto& row : *lockedRows)
  {
    byId.emplace(row.id(), row);
  }
  std::map<Account, AccountData> states;
  for (const auto& [account, id] : ids)
  {
    const auto* const state = boxpp::valueAt(byId, id);
    if (!state)
    {
      return outcome(PostingResult::Unavailable, "lockAccounts didn't return ledger account " + idText(id));
    }
    states.emplace(account, *state);
  }

  // 2. Idempotency, checked under the locks with a locking read so a concurrent twin is seen.
  const auto before        = postedBefore(tx, spec.idempotency_key(), hash, reverses);
  const auto* const answer = valueOf(before);
  if (!answer)
  {
    return storageOutcome(failureOf(before));
  }
  if (*answer)
  {
    return **answer;
  }

  // 2b. Journal entries acted on (a rollback's targets) and reversals, also under the locks: a
  // target that was reversed or already acted on, or a reversal of a journal entry something acted
  // on, would return the same money twice.
  if (const auto refused = checkActedOn(tx, spec, reverses))
  {
    return *refused;
  }

  // 3. Planner: decisions on locked balances.
  std::vector<TransferLine> transfers = spec.transfers();
  std::vector<Account> closeAfter     = spec.close_after();
  if (spec.planner)
  {
    const LockedView view(states);
    const Plan plan = spec.planner(view);
    if (view.misuse())
    {
      return outcome(PostingResult::Invalid, *view.misuse());
    }
    if (plan.reject())
    {
      return outcome(PostingResult::PreconditionFailed, plan.reject()->value());
    }
    for (const auto& transferLine : plan.transfers())
    {
      if (const auto error = validateTransfer(*catalog, *templateDef, transferLine, reversal))
      {
        return outcome(PostingResult::Invalid, "planner: " + *error);
      }
      if (states.find(transferLine.from()) == states.end() || states.find(transferLine.to()) == states.end())
      {
        return outcome(PostingResult::Invalid, "planner used an undeclared account");
      }
      transfers.push_back(transferLine);
    }
    for (const auto& account : plan.close_after())
    {
      if (states.find(account) == states.end())
      {
        return outcome(PostingResult::Invalid, "planner closes an undeclared account");
      }
      closeAfter.push_back(account);
    }
  }
  if (transfers.empty())
  {
    if (!spec.planner)
    {
      return outcome(PostingResult::Invalid, "nothing to post");
    }
    // Nothing moves. Accounts the journal entry would close are closed if they are empty: no journal
    // entry is written, but the call commits (e.g. a tournament whose pool is already empty).
    std::vector<Account> closed;
    for (const auto& account : closeAfter)
    {
      const auto* const state = boxpp::valueAt(states, account);
      const auto* const id    = boxpp::valueAt(ids, account);
      if (!state || !id)
      {
        return outcome(PostingResult::Invalid, "closes an undeclared account: " + stableText(account));
      }
      if (state->balance().value() != 0)
      {
        return outcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + stableText(account));
      }
      if (state->status_id() == AccountStatus::Open && std::find(closed.begin(), closed.end(), account) == closed.end())
      {
        if (const auto failure = tx.closeAccount(*id))
        {
          return storageOutcome(*failure);
        }
        closed.push_back(account);
      }
    }
    return outcomeOf({
      .result = PostingResult::NothingToPost,
      .closed = std::move(closed),
    });
  }

  // 4. Compute the effect: every account a transfer moves, from its locked state, then the postings
  // with seq and balance_after, per account in transfer order.
  std::map<Account, AccountData> work;
  for (const auto& transferLine : transfers)
  {
    for (const Account* const account : {&transferLine.from(), &transferLine.to()})
    {
      const auto* const state = boxpp::valueAt(states, *account);
      if (!state)
      {
        return outcome(PostingResult::Invalid, "a transfer on an undeclared account: " + stableText(*account));
      }
      if (state->status_id() != AccountStatus::Open)
      {
        return outcome(PostingResult::AccountClosed, "ledger account closed: " + stableText(*account));
      }
      work.emplace(*account, *state);
    }
  }

  // What each transfer does to its two accounts, before the journal entry and the transfer have
  // ids. A value its model refuses is a refused posting (Invalid).
  std::vector<PostingLegData> legs;
  legs.reserve(transfers.size() * 2);
  for (const auto& transferLine : transfers)
  {
    const auto fromIt = work.find(transferLine.from());
    const auto toIt   = work.find(transferLine.to());
    if (fromIt == work.end() || toIt == work.end())
    {
      return outcome(PostingResult::Invalid, "a transfer on an undeclared account");
    }
    const Amount amount = transferLine.amount().value();
    const auto debited  = moved(fromIt->second, -amount);
    const auto credited = moved(toIt->second, amount);
    if (!debited.value || !credited.value)
    {
      return outcome(PostingResult::Invalid, debited.value ? credited.error : debited.error);
    }
    // Every posting, not just the final balance: the reconciler checks each balance_after (I4), so
    // a template that dips an account below zero inside the journal entry is refused here.
    const auto* const fromType = catalog->accountType(transferLine.from().type_id());
    if (!fromType)
    {
      return outcome(PostingResult::Invalid, "unknown account type: " + stableText(transferLine.from()));
    }
    if (debited.value->balance().value() < 0 && !fromType->allow_negative())
    {
      return outcome(PostingResult::InsufficientFunds, "insufficient funds on " + fromType->code().value() + " (" + stableText(transferLine.from()) + ")");
    }
    fromIt->second    = *debited.value;
    toIt->second      = *credited.value;
    const auto debit  = legOf(fromIt->second, -amount);
    const auto credit = legOf(toIt->second, amount);
    if (!debit.value || !credit.value)
    {
      return outcome(PostingResult::Invalid, debit.value ? credit.error : debit.error);
    }
    legs.push_back(*debit.value);
    legs.push_back(*credit.value);
  }

  for (const auto& [account, after] : work)
  {
    const auto* const type = catalog->accountType(account.type_id());
    if (!type)
    {
      return outcome(PostingResult::Invalid, "unknown account type: " + stableText(account));
    }
    if (after.balance().value() < 0 && !type->allow_negative())
    {
      return outcome(PostingResult::InsufficientFunds, "insufficient funds on " + type->code().value() + " (" + stableText(account) + ")");
    }
  }
  for (const auto& account : closeAfter)
  {
    const auto* const after = boxpp::valueAt(work, account);
    const auto* const state = boxpp::valueAt(states, account);
    const auto* const last  = after ? after : state;
    if (!last)
    {
      return outcome(PostingResult::Invalid, "closes an undeclared account: " + stableText(account));
    }
    if (last->balance().value() != 0)
    {
      return outcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + stableText(account));
    }
  }

  // 5. Write: the journal entry, its links, transfers and postings, the account balances.
  const auto storedHash = asResult(ledger_api::RequestHash::create(hash));
  if (!storedHash.value)
  {
    return outcome(PostingResult::Invalid, "journal entry: " + storedHash.error);
  }
  const auto journalEntry = asResult(NewJournalEntryDataValidator::create({
    .template_id               = spec.template_id(),
    .template_version          = spec.template_version(),
    .reason_id                 = spec.reason_id(),
    .service                   = service,
    .idempotency_key           = spec.idempotency_key(),
    .reverses_journal_entry_id = reverses,
    .actor                     = spec.actor(),
    .comment                   = spec.comment(),
    .request_hash              = *storedHash.value,
    .metadata                  = spec.metadata(),
  }));
  if (!journalEntry.value)
  {
    return outcome(PostingResult::Invalid, "journal entry: " + journalEntry.error);
  }
  const auto inserted              = tx.insertJournalEntry(*journalEntry.value);
  const auto* const journalEntryId = valueOf(inserted);
  if (!journalEntryId)
  {
    const StorageFailure failure = failureOf(inserted);
    // A concurrent twin committed the same key (or reversal) first: answer as it did.
    if (failure.fault() == StorageFault::Duplicate)
    {
      const auto twin           = postedBefore(tx, spec.idempotency_key(), hash, reverses);
      const auto* const twinned = valueOf(twin);
      if (!twinned)
      {
        return storageOutcome(failureOf(twin));
      }
      if (*twinned)
      {
        return **twinned;
      }
    }
    return storageOutcome(failure);
  }
  const JournalEntryId entryId = *journalEntryId;

  std::vector<JournalEntryLink> links = spec.links();
  for (const auto& id : spec.acts_on())
  {
    const auto link = actedOnLink(id);
    if (!link.value)
    {
      return outcome(PostingResult::Invalid, link.error);
    }
    links.push_back(*link.value);
  }
  if (!links.empty())
  {
    if (const auto failure = tx.insertLinks(entryId, links))
    {
      return storageOutcome(*failure);
    }
  }

  std::vector<PostingData> postings;
  postings.reserve(legs.size());
  std::vector<PostedTransfer> postedTransfers;
  postedTransfers.reserve(transfers.size());
  std::uint64_t transferIndex = 0; // the transfer at transferIndex made legs 2 x transferIndex (from) and 2 x transferIndex + 1 (to)
  for (const auto& transferLine : transfers)
  {
    const auto* const fromId = boxpp::valueAt(ids, transferLine.from());
    const auto* const toId   = boxpp::valueAt(ids, transferLine.to());
    if (!fromId || !toId)
    {
      return outcome(PostingResult::Invalid, "a transfer on an undeclared account");
    }
    const auto transfer = asResult(NewTransferDataValidator::create({
      .journal_entry_id = entryId,
      .from_account_id  = *fromId,
      .to_account_id    = *toId,
      .amount           = transferLine.amount(),
      .group_ref        = transferLine.group_ref(),
    }));
    if (!transfer.value)
    {
      return outcome(PostingResult::Invalid, "transfer: " + transfer.error);
    }
    const auto insertedTransfer  = tx.insertTransfer(*transfer.value);
    const auto* const transferId = valueOf(insertedTransfer);
    if (!transferId)
    {
      return storageOutcome(failureOf(insertedTransfer));
    }
    const auto* const debit  = boxpp::elementAt(legs, 2 * transferIndex);
    const auto* const credit = boxpp::elementAt(legs, 2 * transferIndex + 1);
    if (!debit || !credit)
    {
      return outcome(PostingResult::Invalid, "the postings are out of step with the transfers");
    }
    for (const PostingLegData* const leg : {debit, credit})
    {
      const auto posting = asResult(PostingDataValidator::create({
        .account_id       = leg->account_id(),
        .seq              = leg->seq(),
        .amount           = leg->amount(),
        .balance_after    = leg->balance_after(),
        .journal_entry_id = entryId,
        .transfer_id      = *transferId,
      }));
      if (!posting.value)
      {
        return outcome(PostingResult::Invalid, "posting: " + posting.error);
      }
      postings.push_back(*posting.value);
    }
    const auto posted = asResult(PostedTransferValidator::create({
      .from            = transferLine.from(),
      .to              = transferLine.to(),
      .amount          = transferLine.amount(),
      .group_ref       = transferLine.group_ref(),
      .id              = *transferId,
      .from_account_id = *fromId,
      .to_account_id   = *toId,
    }));
    if (!posted.value)
    {
      return outcome(PostingResult::Invalid, "transfer: " + posted.error);
    }
    postedTransfers.push_back(*posted.value);
    ++transferIndex;
  }
  if (const auto failure = tx.insertPostings(postings))
  {
    return storageOutcome(*failure);
  }

  for (const auto& [account, after] : work)
  {
    const auto* const original = boxpp::valueAt(states, account);
    if (!original)
    {
      return outcome(PostingResult::Invalid, "a transfer on an undeclared account: " + stableText(account));
    }
    const auto updated      = tx.updateAccount(after, original->seq());
    const auto* const wrote = valueOf(updated);
    if (!wrote)
    {
      return storageOutcome(failureOf(updated));
    }
    // The seq guard failed although we held the lock: something wrote around the engine. Never
    // retried silently.
    if (!*wrote)
    {
      return storageOutcome(storageFailure(StorageFault::ConcurrencyViolation, "seq guard failed on ledger account " + idText(after.id())));
    }
  }
  std::set<AccountId> closed;
  for (const auto& account : closeAfter)
  {
    const auto* const id = boxpp::valueAt(ids, account);
    if (!id)
    {
      return outcome(PostingResult::Invalid, "closes an undeclared account: " + stableText(account));
    }
    if (!closed.insert(*id).second)
    {
      continue;
    }
    if (const auto failure = tx.closeAccount(*id))
    {
      return storageOutcome(*failure);
    }
  }
  std::vector<AccountBalance> balances;
  balances.reserve(work.size());
  for (const auto& [account, after] : work)
  {
    balances.push_back(balanceOfAccount(after, closed.find(after.id()) != closed.end()));
  }
  return outcomeOf({
    .result           = PostingResult::Posted,
    .journal_entry_id = entryId,
    .balances         = std::move(balances),
    .transfers        = std::move(postedTransfers),
  });
}

PostingResult Ledger::closeAccount(const Account& account) noexcept
{
  Storage* const storage = this->storage();
  if (!storage)
  {
    return PostingResult::Invalid;
  }
  const auto read         = storage->findAccount(account);
  const auto* const found = valueOf(read);
  if (!found)
  {
    return PostingResult::Unavailable;
  }
  if (!*found)
  {
    return PostingResult::PreconditionFailed;
  }
  const AccountId id = (*found)->id();
  return withRetries(
           [&id](StorageTx& tx) noexcept
           {
             const auto locked      = tx.lockAccounts({id});
             const auto* const rows = valueOf(locked);
             if (!rows)
             {
               return storageOutcome(failureOf(locked));
             }
             const auto* const state = boxpp::firstOf(*rows);
             if (rows->size() != 1 || !state)
             {
               return outcome(PostingResult::Unavailable, "lockAccounts returned the wrong number of rows");
             }
             if (state->status_id() != AccountStatus::Open)
             {
               return outcome(PostingResult::AlreadyPosted);
             }
             if (state->balance().value() != 0)
             {
               return outcome(PostingResult::PreconditionFailed, "the account holds " + std::to_string(state->balance().value()));
             }
             if (const auto failure = tx.closeAccount(id))
             {
               return storageOutcome(*failure);
             }
             return outcome(PostingResult::Posted);
           })
    .result();
}

ReadResult<Amount> Ledger::balanceOf(const Account& account) const noexcept
{
  Storage* const storage = this->storage();
  if (!storage)
  {
    return ReadResult<Amount>::fail(StorageFault::Failed, notReady(catalog_));
  }
  const auto read         = storage->findAccount(account);
  const auto* const found = valueOf(read);
  if (!found)
  {
    return ReadResult<Amount>::fail(failureOf(read));
  }
  return ReadResult<Amount>::of(*found ? (*found)->balance().value() : 0);
}

ReadResult<std::optional<AccountData>> Ledger::account(const Account& account) const noexcept
{
  Storage* const storage = this->storage();
  if (!storage)
  {
    return ReadResult<std::optional<AccountData>>::fail(StorageFault::Failed, notReady(catalog_));
  }
  return storage->findAccount(account);
}

ReadResult<std::vector<AccountData>>
Ledger::balancesOf(const OwnerType ownerType, const OwnerId& owner, const std::optional<MoneyConfig>& moneyConfig) const noexcept
{
  Storage* const storage = this->storage();
  if (!storage)
  {
    return ReadResult<std::vector<AccountData>>::fail(StorageFault::Failed, notReady(catalog_));
  }
  std::vector<AccountType> types;
  for (const auto& [id, def] : catalog().accountTypes())
  {
    if (def.owner_type_id() == ownerType)
    {
      types.push_back(id);
    }
  }
  if (types.empty())
  {
    return ReadResult<std::vector<AccountData>>::of({});
  }
  const auto read            = storage->accountsOfOwner(owner, types);
  const auto* const accounts = valueOf(read);
  if (!accounts)
  {
    return ReadResult<std::vector<AccountData>>::fail(failureOf(read));
  }
  std::vector<AccountData> out;
  for (const auto& account : *accounts)
  {
    if (!moneyConfig || inMoneyConfig(account, *moneyConfig))
    {
      out.push_back(account);
    }
  }
  return ReadResult<std::vector<AccountData>>::of(std::move(out));
}

ReadResult<std::optional<JournalEntryId>>
Ledger::latestJournalEntryOf(const OwnerId& owner, const AccountType type, const JournalTemplate journalTemplate) const noexcept
{
  Storage* const storage = this->storage();
  if (!storage)
  {
    return ReadResult<std::optional<JournalEntryId>>::fail(StorageFault::Failed, notReady(catalog_));
  }
  const auto read            = storage->accountsOfOwner(owner, {type});
  const auto* const accounts = valueOf(read);
  if (!accounts)
  {
    return ReadResult<std::optional<JournalEntryId>>::fail(failureOf(read));
  }
  std::vector<AccountId> ids;
  ids.reserve(accounts->size());
  for (const auto& account : *accounts)
  {
    ids.push_back(account.id());
  }
  return storage->latestJournalEntryOf(ids, journalTemplate);
}

ReadResult<std::optional<JournalEntryData>> Ledger::journalEntry(const JournalEntryId& id) const noexcept
{
  Storage* const storage = this->storage();
  if (!storage)
  {
    return ReadResult<std::optional<JournalEntryData>>::fail(StorageFault::Failed, notReady(catalog_));
  }
  return storage->journalEntry(id);
}

ReadResult<std::vector<JournalEntryData>> Ledger::journalEntriesByLink(const JournalEntryLink& link) const noexcept
{
  Storage* const storage = this->storage();
  if (!storage)
  {
    return ReadResult<std::vector<JournalEntryData>>::fail(StorageFault::Failed, notReady(catalog_));
  }
  const auto read       = storage->journalEntriesByLink(link);
  const auto* const ids = valueOf(read);
  if (!ids)
  {
    return ReadResult<std::vector<JournalEntryData>>::fail(failureOf(read));
  }
  std::vector<JournalEntryData> out;
  out.reserve(ids->size());
  for (const auto& id : *ids)
  {
    const auto entry        = storage->journalEntry(id);
    const auto* const found = valueOf(entry);
    if (!found)
    {
      return ReadResult<std::vector<JournalEntryData>>::fail(failureOf(entry));
    }
    if (*found)
    {
      out.push_back(**found);
    }
  }
  return ReadResult<std::vector<JournalEntryData>>::of(std::move(out));
}

} // namespace ledger
