#include "ledger/engine/detail/PostingRun.hpp"

#include "AccountBalanceValidator.hpp"
#include "AccountDataValidator.hpp"
#include "JournalEntryLinkValidator.hpp"
#include "NewJournalEntryDataValidator.hpp"
#include "NewTransferDataValidator.hpp"
#include "PostedTransferValidator.hpp"
#include "PostingDataValidator.hpp"
#include "PostingLegDataValidator.hpp"
#include "generated/cpp/types/LinkRef.hpp"
#include "generated/cpp/types/RequestHash.hpp"
#include "ledger/core/AsCents.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/JsonText.hpp"
#include "ledger/core/RequestHash.hpp"
#include "ledger/core/StorageFailures.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/core/Validation.hpp"
#include "ledger/engine/detail/LockedView.hpp"
#include "ledger/engine/detail/PostingOutcomes.hpp"

#include <algorithm>
#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

namespace
{

// AlreadyPosted / IdempotencyConflict for a key used before, nullopt when it's new.
StorageResult<std::optional<PostingOutcome>> checkIdempotency(StorageTx& tx, const IdempotencyKey& key, const std::string& requestHash) noexcept
{
  const StorageResult<std::optional<JournalEntryHeaderData>> found = tx.findByIdempotencyKey(key);
  const std::optional<JournalEntryHeaderData>* const header        = valueOf(found);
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
    before.request_hash().value() != requestHash
      ? outcome(PostingResult::IdempotencyConflict, "idempotency key " + key.value() + " was used for a different request", before.id())
      : outcome(PostingResult::AlreadyPosted, {}, before.id()));
}

// The link from a journal entry to one it acts on (a rollback's target).
Result<JournalEntryLink> actedOnLink(const JournalEntryId& id) noexcept
{
  const Result<LinkRef> ref = asResult(LinkRef::create(id.toString()));
  if (!ref.value)
  {
    return Result<JournalEntryLink>::fail("journal entry link: " + ref.error);
  }
  return asResult(JournalEntryLinkValidator::create({
    .type_id = LinkType::JournalEntry,
    .ref     = *ref.value,
  }));
}

// The journal entries that acted on `id`.
StorageResult<std::vector<JournalEntryId>> actorsOf(StorageTx& tx, const JournalEntryId& id) noexcept
{
  const Result<JournalEntryLink> link = actedOnLink(id);
  if (!link.value)
  {
    return StorageResult<std::vector<JournalEntryId>>::fail(StorageFault::Failed, link.error);
  }
  return tx.journalEntriesWithLink(*link.value);
}

// The account after `delta` moved on it: its balance, and its seq one further.
Result<AccountData> moved(const AccountData& account, const Cents& delta) noexcept
{
  const std::optional<Cents> balance = checked::add(account.balance(), delta);
  if (!balance)
  {
    return Result<AccountData>::fail("balance overflow");
  }
  const Result<Seq> version = asResult(Seq::create(account.seq().value() + 1));
  if (!version.value)
  {
    return Result<AccountData>::fail("ledger account " + account.id().toString() + ": " + version.error);
  }
  AccountData::Fields changed = account.fields();
  changed.balance             = *balance;
  changed.seq                 = *version.value;
  return asResult(AccountDataValidator::create(changed));
}

// One side of a transfer, on the account as it is after it.
Result<PostingLegData> legOf(const AccountData& after, const Cents& amount) noexcept
{
  const Result<NonZeroCents> signedAmount = asResult(NonZeroCents::create(amount.value()));
  if (!signedAmount.value)
  {
    return Result<PostingLegData>::fail("posting on ledger account " + after.id().toString() + ": " + signedAmount.error);
  }
  return asResult(PostingLegDataValidator::create({
    .account_id    = after.id(),
    .seq           = after.seq(),
    .amount        = *signedAmount.value,
    .balance_after = after.balance(),
  }));
}

// A leg as the posting stored for the journal entry's transfer.
Result<PostingData> postingOf(const PostingLegData& leg, const JournalEntryId& journalEntryId, const TransferId& transferId) noexcept
{
  return asResult(PostingDataValidator::create({
    .account_id       = leg.account_id(),
    .seq              = leg.seq(),
    .amount           = leg.amount(),
    .balance_after    = leg.balance_after(),
    .journal_entry_id = journalEntryId,
    .transfer_id      = transferId,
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
  AccountBalance::Fields changed = balance.fields();
  changed.status_id              = AccountStatus::Closed;
  return expectValid(AccountBalanceValidator::create(changed), "a closed account's balance");
}

} // namespace

PostingRun::PostingRun(StorageTx& tx,
                       const Catalog& catalog,
                       const LedgerOperationDef& operationDef,
                       const JournalEntrySpec& spec,
                       const ServiceName& service,
                       const std::optional<JournalEntryId>& reverses) noexcept
  : tx_(tx)
  , catalog_(catalog)
  , operationDef_(operationDef)
  , spec_(spec)
  , service_(service)
  , reverses_(reverses)
  , requestHash_(requestHash(spec, service))
  , transfers_(spec.transfers())
  , closeAfter_(spec.close_after())
{
}

PostingOutcome PostingRun::run() noexcept
{
  if (const std::optional<PostingOutcome> answer = lockDeclaredAccounts())
  {
    return *answer;
  }
  if (const std::optional<PostingOutcome> answer = answerIfPostedBefore())
  {
    return *answer;
  }
  if (const std::optional<PostingOutcome> answer = checkActedOn())
  {
    return *answer;
  }
  if (const std::optional<PostingOutcome> answer = runPlanner())
  {
    return *answer;
  }
  if (transfers_.empty())
  {
    return spec_.planner ? closeEmptyAccounts() : outcome(PostingResult::Invalid, "nothing to post");
  }
  if (const std::optional<PostingOutcome> answer = collectMovedAccounts())
  {
    return *answer;
  }
  if (const std::optional<PostingOutcome> answer = computeLegs())
  {
    return *answer;
  }
  if (const std::optional<PostingOutcome> answer = checkFinalBalances())
  {
    return *answer;
  }
  return write();
}

std::optional<PostingOutcome> PostingRun::lockDeclaredAccounts() noexcept
{
  std::set<Account> declared(spec_.reads().begin(), spec_.reads().end());
  for (const TransferLine& transferLine : spec_.transfers())
  {
    declared.insert(transferLine.from());
    declared.insert(transferLine.to());
  }
  declared.insert(spec_.close_after().begin(), spec_.close_after().end());

  for (const Account& account : declared)
  {
    const StorageResult<AccountId> resolved = tx_.resolveAccount(account);
    const AccountId* const id               = valueOf(resolved);
    if (!id)
    {
      return storageOutcome(failureOf(resolved));
    }
    ids_.emplace(account, *id);
  }
  std::vector<AccountId> sortedIds;
  sortedIds.reserve(ids_.size());
  for (const auto& [account, id] : ids_)
  {
    sortedIds.push_back(id);
  }
  std::sort(sortedIds.begin(), sortedIds.end());
  sortedIds.erase(std::unique(sortedIds.begin(), sortedIds.end()), sortedIds.end());
  const StorageResult<std::vector<AccountData>> locked = tx_.lockAccounts(sortedIds);
  const std::vector<AccountData>* const lockedRows     = valueOf(locked);
  if (!lockedRows)
  {
    return storageOutcome(failureOf(locked));
  }
  if (lockedRows->size() != sortedIds.size())
  {
    return outcome(PostingResult::Unavailable, "lockAccounts returned the wrong number of rows");
  }
  std::map<AccountId, AccountData> lockedById;
  for (const AccountData& row : *lockedRows)
  {
    lockedById.emplace(row.id(), row);
  }
  for (const auto& [account, id] : ids_)
  {
    const AccountData* const state = boxpp::valueAt(lockedById, id);
    if (!state)
    {
      return outcome(PostingResult::Unavailable, "lockAccounts didn't return ledger account " + id.toString());
    }
    lockedStates_.emplace(account, *state);
  }
  return std::nullopt;
}

StorageResult<std::optional<PostingOutcome>> PostingRun::postedBefore() noexcept
{
  if (spec_.idempotency_key())
  {
    const StorageResult<std::optional<PostingOutcome>> idempotent = checkIdempotency(tx_, *spec_.idempotency_key(), requestHash_);
    const std::optional<PostingOutcome>* const seen               = valueOf(idempotent);
    if (!seen || *seen)
    {
      return idempotent;
    }
  }
  if (reverses_)
  {
    const StorageResult<std::optional<JournalEntryId>> reversal = tx_.findReversalOf(*reverses_);
    const std::optional<JournalEntryId>* const reversed         = valueOf(reversal);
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

std::optional<PostingOutcome> PostingRun::answerIfPostedBefore() noexcept
{
  const StorageResult<std::optional<PostingOutcome>> before = postedBefore();
  const std::optional<PostingOutcome>* const answer         = valueOf(before);
  if (!answer)
  {
    return storageOutcome(failureOf(before));
  }
  return *answer;
}

std::optional<PostingOutcome> PostingRun::checkActedOn() noexcept
{
  if (reverses_)
  {
    const StorageResult<std::vector<JournalEntryId>> actors = actorsOf(tx_, *reverses_);
    const std::vector<JournalEntryId>* const found          = valueOf(actors);
    if (!found)
    {
      return storageOutcome(failureOf(actors));
    }
    if (const JournalEntryId* const actor = boxpp::firstOf(*found))
    {
      return outcome(PostingResult::PreconditionFailed,
                     "journal entry " + reverses_->toString() + " was acted on by journal entry " + actor->toString() + " (a rollback): it can't be reversed");
    }
  }
  for (const JournalEntryId& target : spec_.acts_on())
  {
    if (const std::optional<PostingOutcome> answer = checkActedOnTarget(target))
    {
      return answer;
    }
  }
  return std::nullopt;
}

std::optional<PostingOutcome> PostingRun::checkActedOnTarget(const JournalEntryId& target) noexcept
{
  const StorageResult<std::optional<JournalEntryData>> read = tx_.loadJournalEntry(target);
  const std::optional<JournalEntryData>* const loaded       = valueOf(read);
  if (!loaded)
  {
    return storageOutcome(failureOf(read));
  }
  if (!*loaded)
  {
    return outcome(PostingResult::Invalid, "no journal entry " + target.toString() + " to act on");
  }
  const StorageResult<std::optional<JournalEntryId>> reversal = tx_.findReversalOf(target);
  const std::optional<JournalEntryId>* const reversed         = valueOf(reversal);
  if (!reversed)
  {
    return storageOutcome(failureOf(reversal));
  }
  if (*reversed)
  {
    return outcome(PostingResult::PreconditionFailed, "journal entry " + target.toString() + " was reversed by journal entry " + (**reversed).toString());
  }
  const StorageResult<std::vector<JournalEntryId>> actors = actorsOf(tx_, target);
  const std::vector<JournalEntryId>* const found          = valueOf(actors);
  if (!found)
  {
    return storageOutcome(failureOf(actors));
  }
  if (const JournalEntryId* const actor = boxpp::firstOf(*found))
  {
    return outcome(PostingResult::PreconditionFailed, "journal entry " + target.toString() + " was already acted on by journal entry " + actor->toString());
  }
  return std::nullopt;
}

std::optional<PostingOutcome> PostingRun::runPlanner() noexcept
{
  if (!spec_.planner)
  {
    return std::nullopt;
  }
  const LockedView view(lockedStates_);
  const Plan plan = spec_.planner(view);
  if (view.misuse())
  {
    return outcome(PostingResult::Invalid, *view.misuse());
  }
  if (plan.reject())
  {
    return outcome(PostingResult::PreconditionFailed, plan.reject()->value());
  }
  for (const TransferLine& transferLine : plan.transfers())
  {
    if (const std::optional<std::string> error = validateTransfer(catalog_, operationDef_, transferLine, reverses_.has_value()))
    {
      return outcome(PostingResult::Invalid, "planner: " + *error);
    }
    if (lockedStates_.find(transferLine.from()) == lockedStates_.end() || lockedStates_.find(transferLine.to()) == lockedStates_.end())
    {
      return outcome(PostingResult::Invalid, "planner used an undeclared account");
    }
    transfers_.push_back(transferLine);
  }
  for (const Account& account : plan.close_after())
  {
    if (lockedStates_.find(account) == lockedStates_.end())
    {
      return outcome(PostingResult::Invalid, "planner closes an undeclared account");
    }
    closeAfter_.push_back(account);
  }
  return std::nullopt;
}

PostingOutcome PostingRun::closeEmptyAccounts() noexcept
{
  std::vector<Account> closed;
  for (const Account& account : closeAfter_)
  {
    const AccountData* const state = boxpp::valueAt(lockedStates_, account);
    const AccountId* const id      = boxpp::valueAt(ids_, account);
    if (!state || !id)
    {
      return outcome(PostingResult::Invalid, "closes an undeclared account: " + jsonText(account));
    }
    if (state->balance().value() != 0)
    {
      return outcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + jsonText(account));
    }
    if (state->status_id() == AccountStatus::Open && std::find(closed.begin(), closed.end(), account) == closed.end())
    {
      if (const StorageStatus failure = tx_.closeAccount(*id))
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

std::optional<PostingOutcome> PostingRun::collectMovedAccounts() noexcept
{
  for (const TransferLine& transferLine : transfers_)
  {
    for (const Account* const account : {&transferLine.from(), &transferLine.to()})
    {
      const AccountData* const state = boxpp::valueAt(lockedStates_, *account);
      if (!state)
      {
        return outcome(PostingResult::Invalid, "a transfer on an undeclared account: " + jsonText(*account));
      }
      if (state->status_id() != AccountStatus::Open)
      {
        return outcome(PostingResult::AccountClosed, "ledger account closed: " + jsonText(*account));
      }
      accountsAfter_.emplace(*account, *state);
    }
  }
  return std::nullopt;
}

// A value its model refuses is a refused posting (Invalid).
std::optional<PostingOutcome> PostingRun::computeLegs() noexcept
{
  legs_.reserve(transfers_.size() * 2);
  for (const TransferLine& transferLine : transfers_)
  {
    const auto movedFrom = accountsAfter_.find(transferLine.from());
    const auto movedTo   = accountsAfter_.find(transferLine.to());
    if (movedFrom == accountsAfter_.end() || movedTo == accountsAfter_.end())
    {
      return outcome(PostingResult::Invalid, "a transfer on an undeclared account");
    }
    const Cents amount                 = asCents(transferLine.amount());
    const Result<AccountData> debited  = moved(movedFrom->second, asCents(-amount));
    const Result<AccountData> credited = moved(movedTo->second, amount);
    if (!debited.value || !credited.value)
    {
      return outcome(PostingResult::Invalid, debited.value ? credited.error : debited.error);
    }
    // Every posting, not just the final balance: the reconciler checks each balance_after (I4), so
    // an operation that dips an account below zero inside the journal entry is refused here.
    const AccountTypeDef* const fromType = catalog_.accountType(transferLine.from().type_id());
    if (!fromType)
    {
      return outcome(PostingResult::Invalid, "unknown account type: " + jsonText(transferLine.from()));
    }
    if (debited.value->balance().value() < 0 && !fromType->allow_negative())
    {
      return outcome(PostingResult::InsufficientFunds, "insufficient funds on " + fromType->code().value() + " (" + jsonText(transferLine.from()) + ")");
    }
    movedFrom->second                   = *debited.value;
    movedTo->second                     = *credited.value;
    const Result<PostingLegData> debit  = legOf(movedFrom->second, asCents(-amount));
    const Result<PostingLegData> credit = legOf(movedTo->second, amount);
    if (!debit.value || !credit.value)
    {
      return outcome(PostingResult::Invalid, debit.value ? credit.error : debit.error);
    }
    legs_.push_back(*debit.value);
    legs_.push_back(*credit.value);
  }
  return std::nullopt;
}

std::optional<PostingOutcome> PostingRun::checkFinalBalances() const noexcept
{
  for (const auto& [account, after] : accountsAfter_)
  {
    const AccountTypeDef* const type = catalog_.accountType(account.type_id());
    if (!type)
    {
      return outcome(PostingResult::Invalid, "unknown account type: " + jsonText(account));
    }
    if (after.balance().value() < 0 && !type->allow_negative())
    {
      return outcome(PostingResult::InsufficientFunds, "insufficient funds on " + type->code().value() + " (" + jsonText(account) + ")");
    }
  }
  for (const Account& account : closeAfter_)
  {
    const AccountData* const after = boxpp::valueAt(accountsAfter_, account);
    const AccountData* const state = boxpp::valueAt(lockedStates_, account);
    const AccountData* const last  = after ? after : state;
    if (!last)
    {
      return outcome(PostingResult::Invalid, "closes an undeclared account: " + jsonText(account));
    }
    if (last->balance().value() != 0)
    {
      return outcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + jsonText(account));
    }
  }
  return std::nullopt;
}

PostingOutcome PostingRun::write() noexcept
{
  const Result<NewJournalEntryData> journalEntry = newJournalEntry();
  if (!journalEntry.value)
  {
    return outcome(PostingResult::Invalid, "journal entry: " + journalEntry.error);
  }
  const StorageResult<JournalEntryId> inserted = tx_.insertJournalEntry(*journalEntry.value);
  const JournalEntryId* const journalEntryId   = valueOf(inserted);
  if (!journalEntryId)
  {
    return answerToFailedInsert(failureOf(inserted));
  }
  if (const std::optional<PostingOutcome> answer = insertLinks(*journalEntryId))
  {
    return *answer;
  }
  if (const std::optional<PostingOutcome> answer = insertTransfersAndPostings(*journalEntryId))
  {
    return *answer;
  }
  if (const std::optional<PostingOutcome> answer = updateBalances())
  {
    return *answer;
  }
  if (const std::optional<PostingOutcome> answer = closeAccounts())
  {
    return *answer;
  }
  return posted(*journalEntryId);
}

Result<NewJournalEntryData> PostingRun::newJournalEntry() const noexcept
{
  const Result<ledger_api::RequestHash> storedHash = asResult(ledger_api::RequestHash::create(requestHash_));
  if (!storedHash.value)
  {
    return Result<NewJournalEntryData>::fail(storedHash.error);
  }
  return asResult(NewJournalEntryDataValidator::create({
    .operation_id              = spec_.operation_id(),
    .operation_version         = spec_.operation_version(),
    .reason_id                 = spec_.reason_id(),
    .service                   = service_,
    .idempotency_key           = spec_.idempotency_key(),
    .reverses_journal_entry_id = reverses_,
    .actor                     = spec_.actor(),
    .comment                   = spec_.comment(),
    .request_hash              = *storedHash.value,
    .metadata                  = spec_.metadata(),
  }));
}

PostingOutcome PostingRun::answerToFailedInsert(const StorageFailure& failure) noexcept
{
  // A concurrent twin committed the same key (or reversal) first: answer as it did.
  if (failure.fault() == StorageFault::Duplicate)
  {
    const StorageResult<std::optional<PostingOutcome>> twin = postedBefore();
    const std::optional<PostingOutcome>* const twinAnswer   = valueOf(twin);
    if (!twinAnswer)
    {
      return storageOutcome(failureOf(twin));
    }
    if (*twinAnswer)
    {
      return **twinAnswer;
    }
  }
  return storageOutcome(failure);
}

std::optional<PostingOutcome> PostingRun::insertLinks(const JournalEntryId& journalEntryId) noexcept
{
  std::vector<JournalEntryLink> links = spec_.links();
  for (const JournalEntryId& target : spec_.acts_on())
  {
    const Result<JournalEntryLink> link = actedOnLink(target);
    if (!link.value)
    {
      return outcome(PostingResult::Invalid, link.error);
    }
    links.push_back(*link.value);
  }
  if (links.empty())
  {
    return std::nullopt;
  }
  if (const StorageStatus failure = tx_.insertLinks(journalEntryId, links))
  {
    return storageOutcome(*failure);
  }
  return std::nullopt;
}

std::optional<PostingOutcome> PostingRun::insertTransfersAndPostings(const JournalEntryId& journalEntryId) noexcept
{
  std::vector<PostingData> postings;
  postings.reserve(legs_.size());
  postedTransfers_.reserve(transfers_.size());
  std::uint64_t transferIndex = 0;
  for (const TransferLine& transferLine : transfers_)
  {
    const AccountId* const fromId = boxpp::valueAt(ids_, transferLine.from());
    const AccountId* const toId   = boxpp::valueAt(ids_, transferLine.to());
    if (!fromId || !toId)
    {
      return outcome(PostingResult::Invalid, "a transfer on an undeclared account");
    }
    const Result<NewTransferData> transfer = asResult(NewTransferDataValidator::create({
      .journal_entry_id = journalEntryId,
      .from_account_id  = *fromId,
      .to_account_id    = *toId,
      .amount           = transferLine.amount(),
      .group_ref        = transferLine.group_ref(),
    }));
    if (!transfer.value)
    {
      return outcome(PostingResult::Invalid, "transfer: " + transfer.error);
    }
    const StorageResult<TransferId> insertedTransfer = tx_.insertTransfer(*transfer.value);
    const TransferId* const transferId               = valueOf(insertedTransfer);
    if (!transferId)
    {
      return storageOutcome(failureOf(insertedTransfer));
    }
    const PostingLegData* const debit  = boxpp::elementAt(legs_, 2 * transferIndex);
    const PostingLegData* const credit = boxpp::elementAt(legs_, 2 * transferIndex + 1);
    if (!debit || !credit)
    {
      return outcome(PostingResult::Invalid, "the postings are out of step with the transfers");
    }
    for (const PostingLegData* const leg : {debit, credit})
    {
      const Result<PostingData> posting = postingOf(*leg, journalEntryId, *transferId);
      if (!posting.value)
      {
        return outcome(PostingResult::Invalid, "posting: " + posting.error);
      }
      postings.push_back(*posting.value);
    }
    const Result<PostedTransfer> postedTransfer = asResult(PostedTransferValidator::create({
      .from            = transferLine.from(),
      .to              = transferLine.to(),
      .amount          = transferLine.amount(),
      .group_ref       = transferLine.group_ref(),
      .id              = *transferId,
      .from_account_id = *fromId,
      .to_account_id   = *toId,
    }));
    if (!postedTransfer.value)
    {
      return outcome(PostingResult::Invalid, "transfer: " + postedTransfer.error);
    }
    postedTransfers_.push_back(*postedTransfer.value);
    ++transferIndex;
  }
  if (const StorageStatus failure = tx_.insertPostings(postings))
  {
    return storageOutcome(*failure);
  }
  return std::nullopt;
}

std::optional<PostingOutcome> PostingRun::updateBalances() noexcept
{
  std::vector<AccountData> updated;
  std::vector<Seq> expectedSeqs;
  for (const auto& [account, after] : accountsAfter_)
  {
    const AccountData* const locked = boxpp::valueAt(lockedStates_, account);
    if (!locked)
    {
      return outcome(PostingResult::Invalid, "a transfer on an undeclared account: " + jsonText(account));
    }
    updated.push_back(after);
    expectedSeqs.push_back(locked->seq());
  }
  const StorageResult<bool> written = tx_.updateAccounts(updated, expectedSeqs);
  const bool* const wrote           = valueOf(written);
  if (!wrote)
  {
    return storageOutcome(failureOf(written));
  }
  // A seq guard failed although we held the locks: something wrote around the engine. Never
  // retried silently.
  if (!*wrote)
  {
    return storageOutcome(storageFailure(StorageFault::ConcurrencyViolation, "seq guard failed on one of the posting's ledger accounts"));
  }
  return std::nullopt;
}

std::optional<PostingOutcome> PostingRun::closeAccounts() noexcept
{
  for (const Account& account : closeAfter_)
  {
    const AccountId* const id = boxpp::valueAt(ids_, account);
    if (!id)
    {
      return outcome(PostingResult::Invalid, "closes an undeclared account: " + jsonText(account));
    }
    if (!closed_.insert(*id).second)
    {
      continue;
    }
    if (const StorageStatus failure = tx_.closeAccount(*id))
    {
      return storageOutcome(*failure);
    }
  }
  return std::nullopt;
}

PostingOutcome PostingRun::posted(const JournalEntryId& journalEntryId) const noexcept
{
  std::vector<AccountBalance> balances;
  balances.reserve(accountsAfter_.size());
  for (const auto& [account, after] : accountsAfter_)
  {
    balances.push_back(balanceOfAccount(after, closed_.find(after.id()) != closed_.end()));
  }
  return outcomeOf({
    .result           = PostingResult::Posted,
    .journal_entry_id = journalEntryId,
    .balances         = std::move(balances),
    .transfers        = postedTransfers_,
  });
}

} // namespace ledger
