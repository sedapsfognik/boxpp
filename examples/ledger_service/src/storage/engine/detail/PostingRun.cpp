#include "storage/engine/detail/PostingRun.hpp"

#include "AccountBalanceValidator.hpp"
#include "AccountDataValidator.hpp"
#include "AccountWriteDataValidator.hpp"
#include "JournalEntryLinkValidator.hpp"
#include "JournalEntryWriteDataValidator.hpp"
#include "LockedAccountsDataValidator.hpp"
#include "NewJournalEntryDataValidator.hpp"
#include "PostedTransferValidator.hpp"
#include "PostingLegDataValidator.hpp"
#include "TransferWriteDataValidator.hpp"
#include "generated/cpp/types/LinkRef.hpp"
#include "generated/cpp/types/RequestHash.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/AsResult.hpp"
#include "logic/core/Catalog.hpp"
#include "logic/core/CheckedArithmetic.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/RequestHash.hpp"
#include "storage/engine/detail/LockedView.hpp"
#include "storage/engine/detail/PostingOutcomes.hpp"

#include <algorithm>
#include <set>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace ledger
{

namespace
{

// The answer to a request whose key `before` was posted under: AlreadyPosted for the same request,
// IdempotencyConflict for a different one.
PostingOutcome answerToKeyUsedBefore(const IdempotencyKey& key,
                                     const JournalEntryId& before,
                                     const ledger_api::RequestHash& beforeHash,
                                     const std::string& requestHash) noexcept
{
  return beforeHash.value() != requestHash
           ? getOutcome(PostingResult::IdempotencyConflict, "idempotency key " + key.value() + " was used for a different request", before)
           : getOutcome(PostingResult::AlreadyPosted, {}, before);
}

// The posting's accounts resolved and locked, and with a key, the journal entry already posted under
// it (one round trip where the storage can).
boxpp::StorageResult<LockedAccountsData> lockAccounts(StorageTx& tx, const std::vector<Account>& accounts, const std::optional<IdempotencyKey>& key) noexcept
{
  if (key)
  {
    return tx.lockAccountsAndFindPosted(accounts, *key);
  }

  const boxpp::StorageResult<std::vector<AccountData>> locked = tx.resolveAndLockAccounts(accounts);
  const std::vector<AccountData>* const lockedRows            = valueOf(locked);
  if (!lockedRows)
  {
    return boxpp::StorageResult<LockedAccountsData>::ofError(errorOf(locked));
  }

  return boxpp::StorageResult<LockedAccountsData>::of(expectValid(LockedAccountsDataValidator::create({
                                                                    .accounts      = *lockedRows,
                                                                    .posted_before = std::nullopt,
                                                                  }),
                                                                  "a posting's locked accounts"));
}

// AlreadyPosted / IdempotencyConflict for a key used before, nullopt when it's new.
boxpp::StorageResult<std::optional<PostingOutcome>> checkIdempotency(StorageTx& tx, const IdempotencyKey& key, const std::string& requestHash) noexcept
{
  const boxpp::StorageResult<std::optional<JournalEntryHeaderData>> byIdempotencyKey = tx.getByIdempotencyKey(key);
  const std::optional<JournalEntryHeaderData>* const header                          = valueOf(byIdempotencyKey);
  if (!header)
  {
    return boxpp::StorageResult<std::optional<PostingOutcome>>::ofError(errorOf(byIdempotencyKey));
  }

  if (!*header)
  {
    return boxpp::StorageResult<std::optional<PostingOutcome>>::of(std::nullopt);
  }

  return boxpp::StorageResult<std::optional<PostingOutcome>>::of(answerToKeyUsedBefore(key, (*header)->id(), (*header)->request_hash(), requestHash));
}

// The link from a journal entry to one it acts on (a rollback's target).
Result<JournalEntryLink> getActedOnLink(const JournalEntryId& id) noexcept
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
boxpp::StorageResult<std::vector<JournalEntryId>> getActors(StorageTx& tx, const JournalEntryId& id) noexcept
{
  const Result<JournalEntryLink> actedOnLink = getActedOnLink(id);
  if (!actedOnLink.value)
  {
    return boxpp::StorageResult<std::vector<JournalEntryId>>::ofError(boxpp::StorageErrorType::Unavailable, actedOnLink.error);
  }

  return tx.getJournalEntriesWithLink(*actedOnLink.value);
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
Result<PostingLegData> getLeg(const AccountData& after, const Cents& amount) noexcept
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

// An account's balance as an answer shows it, Closed when the journal entry closed it.
AccountBalance getBalanceOfAccount(const AccountData& account, const bool closed) noexcept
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
                       const LedgerOperationDef& getOperationDef,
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
    return spec_.planner ? closeEmptyAccounts() : getOutcome(PostingResult::Invalid, "nothing to post");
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

  // One call: every account resolved (created where new) and locked in ascending id order, and with
  // a key, the journal entry already posted under it, read under those locks (one round trip on
  // PostgreSQL).
  const std::vector<Account> accounts(declared.begin(), declared.end());
  const boxpp::StorageResult<LockedAccountsData> locked = lockAccounts(tx_, accounts, spec_.idempotency_key());
  const LockedAccountsData* const lockedData            = valueOf(locked);
  if (!lockedData)
  {
    return getStorageOutcome(errorOf(locked));
  }

  postedUnderKey_                                  = lockedData->posted_before();
  const std::vector<AccountData>* const lockedRows = &lockedData->accounts();
  if (lockedRows->size() != accounts.size())
  {
    return getOutcome(PostingResult::Unavailable, "resolveAndLockAccounts returned the wrong number of rows");
  }

  for (std::uint64_t index = 0; index < accounts.size(); ++index)
  {
    const AccountData& state = lockedRows->at(index);
    ids_.emplace(accounts.at(index), state.id());
    lockedStates_.emplace(accounts.at(index), state);
  }

  return std::nullopt;
}

boxpp::StorageResult<std::optional<PostingOutcome>> PostingRun::getPostedBefore() noexcept
{
  if (spec_.idempotency_key())
  {
    const boxpp::StorageResult<std::optional<PostingOutcome>> idempotent = checkIdempotency(tx_, *spec_.idempotency_key(), requestHash_);
    const std::optional<PostingOutcome>* const seen                      = valueOf(idempotent);
    if (!seen || *seen)
    {
      return idempotent;
    }
  }

  return getReversedBefore();
}

boxpp::StorageResult<std::optional<PostingOutcome>> PostingRun::getReversedBefore() noexcept
{
  if (reverses_)
  {
    const boxpp::StorageResult<std::optional<JournalEntryId>> reversal = tx_.getReversal(*reverses_);
    const std::optional<JournalEntryId>* const reversed                = valueOf(reversal);
    if (!reversed)
    {
      return boxpp::StorageResult<std::optional<PostingOutcome>>::ofError(errorOf(reversal));
    }

    if (*reversed)
    {
      return boxpp::StorageResult<std::optional<PostingOutcome>>::of(getOutcome(PostingResult::AlreadyPosted, {}, **reversed));
    }
  }

  return boxpp::StorageResult<std::optional<PostingOutcome>>::of(std::nullopt);
}

std::optional<PostingOutcome> PostingRun::answerIfPostedBefore() noexcept
{
  // The key was looked up with the locks (lockDeclaredAccounts).
  const std::optional<IdempotencyKey>& key = spec_.idempotency_key();
  if (key && postedUnderKey_)
  {
    return answerToKeyUsedBefore(*key, postedUnderKey_->id(), postedUnderKey_->request_hash(), requestHash_);
  }

  const boxpp::StorageResult<std::optional<PostingOutcome>> reversedBefore = getReversedBefore();
  const std::optional<PostingOutcome>* const answer                        = valueOf(reversedBefore);
  if (!answer)
  {
    return getStorageOutcome(errorOf(reversedBefore));
  }

  return *answer;
}

std::optional<PostingOutcome> PostingRun::checkActedOn() noexcept
{
  if (reverses_)
  {
    const boxpp::StorageResult<std::vector<JournalEntryId>> actors = getActors(tx_, *reverses_);
    const std::vector<JournalEntryId>* const found                 = valueOf(actors);
    if (!found)
    {
      return getStorageOutcome(errorOf(actors));
    }

    if (const JournalEntryId* const actor = boxpp::firstOf(*found))
    {
      return getOutcome(PostingResult::PreconditionFailed,
                        "journal entry " + reverses_->toString() + " was acted on by journal entry " + actor->toString() +
                          " (a rollback): it can't be reversed");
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
  const boxpp::StorageResult<std::optional<JournalEntryData>> journalEntry = tx_.getJournalEntry(target);
  const std::optional<JournalEntryData>* const loaded                      = valueOf(journalEntry);
  if (!loaded)
  {
    return getStorageOutcome(errorOf(journalEntry));
  }

  if (!*loaded)
  {
    return getOutcome(PostingResult::Invalid, "no journal entry " + target.toString() + " to act on");
  }

  const boxpp::StorageResult<std::optional<JournalEntryId>> reversal = tx_.getReversal(target);
  const std::optional<JournalEntryId>* const reversed                = valueOf(reversal);
  if (!reversed)
  {
    return getStorageOutcome(errorOf(reversal));
  }

  if (*reversed)
  {
    return getOutcome(PostingResult::PreconditionFailed, "journal entry " + target.toString() + " was reversed by journal entry " + (**reversed).toString());
  }

  const boxpp::StorageResult<std::vector<JournalEntryId>> actors = getActors(tx_, target);
  const std::vector<JournalEntryId>* const found                 = valueOf(actors);
  if (!found)
  {
    return getStorageOutcome(errorOf(actors));
  }

  if (const JournalEntryId* const actor = boxpp::firstOf(*found))
  {
    return getOutcome(PostingResult::PreconditionFailed, "journal entry " + target.toString() + " was already acted on by journal entry " + actor->toString());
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
  if (view.getMisuse())
  {
    return getOutcome(PostingResult::Invalid, *view.getMisuse());
  }

  if (plan.reject())
  {
    return getOutcome(PostingResult::PreconditionFailed, plan.reject()->value());
  }

  for (const TransferLine& transferLine : plan.transfers())
  {
    if (const std::optional<std::string> error = catalog_.checkTransfer(operationDef_, transferLine, reverses_.has_value()))
    {
      return getOutcome(PostingResult::Invalid, "planner: " + *error);
    }

    if (lockedStates_.find(transferLine.from()) == lockedStates_.end() || lockedStates_.find(transferLine.to()) == lockedStates_.end())
    {
      return getOutcome(PostingResult::Invalid, "planner used an undeclared account");
    }

    transfers_.push_back(transferLine);
  }

  for (const Account& account : plan.close_after())
  {
    if (lockedStates_.find(account) == lockedStates_.end())
    {
      return getOutcome(PostingResult::Invalid, "planner closes an undeclared account");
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
      return getOutcome(PostingResult::Invalid, "closes an undeclared account: " + account.toJson());
    }

    if (state->balance().value() != 0)
    {
      return getOutcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + account.toJson());
    }

    if (state->status_id() == AccountStatus::Open && std::find(closed.begin(), closed.end(), account) == closed.end())
    {
      if (const boxpp::StorageResult<void> failure = tx_.closeAccount(*id); !failure.ok())
      {
        return getStorageOutcome(errorOf(failure));
      }

      closed.push_back(account);
    }
  }

  return getOutcomeOf({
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
        return getOutcome(PostingResult::Invalid, "a transfer on an undeclared account: " + account->toJson());
      }

      if (state->status_id() != AccountStatus::Open)
      {
        return getOutcome(PostingResult::AccountClosed, "ledger account closed: " + account->toJson());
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
      return getOutcome(PostingResult::Invalid, "a transfer on an undeclared account");
    }

    const Cents amount                 = asCents(transferLine.amount());
    const Result<AccountData> debited  = moved(movedFrom->second, asCents(-amount));
    const Result<AccountData> credited = moved(movedTo->second, amount);
    if (!debited.value || !credited.value)
    {
      return getOutcome(PostingResult::Invalid, debited.value ? credited.error : debited.error);
    }

    // Every posting, not just the final balance: the reconciler checks each balance_after (I4), so
    // an operation that dips an account below zero inside the journal entry is refused here.
    const AccountTypeDef* const accountType = catalog_.getAccountType(transferLine.from().type_id());
    if (!accountType)
    {
      return getOutcome(PostingResult::Invalid, "unknown account type: " + transferLine.from().toJson());
    }

    if (debited.value->balance().value() < 0 && !accountType->allow_negative())
    {
      return getOutcome(PostingResult::InsufficientFunds, "insufficient funds on " + accountType->code().value() + " (" + transferLine.from().toJson() + ")");
    }

    movedFrom->second                   = *debited.value;
    movedTo->second                     = *credited.value;
    const Result<PostingLegData> leg    = getLeg(movedFrom->second, asCents(-amount));
    const Result<PostingLegData> credit = getLeg(movedTo->second, amount);
    if (!leg.value || !credit.value)
    {
      return getOutcome(PostingResult::Invalid, leg.value ? credit.error : leg.error);
    }

    legs_.push_back(*leg.value);
    legs_.push_back(*credit.value);
  }

  return std::nullopt;
}

std::optional<PostingOutcome> PostingRun::checkFinalBalances() const noexcept
{
  for (const auto& [account, after] : accountsAfter_)
  {
    const AccountTypeDef* const accountType = catalog_.getAccountType(account.type_id());
    if (!accountType)
    {
      return getOutcome(PostingResult::Invalid, "unknown account type: " + account.toJson());
    }

    if (after.balance().value() < 0 && !accountType->allow_negative())
    {
      return getOutcome(PostingResult::InsufficientFunds, "insufficient funds on " + accountType->code().value() + " (" + account.toJson() + ")");
    }
  }

  for (const Account& account : closeAfter_)
  {
    const AccountData* const after = boxpp::valueAt(accountsAfter_, account);
    const AccountData* const state = boxpp::valueAt(lockedStates_, account);
    const AccountData* const last  = after ? after : state;
    if (!last)
    {
      return getOutcome(PostingResult::Invalid, "closes an undeclared account: " + account.toJson());
    }

    if (last->balance().value() != 0)
    {
      return getOutcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + account.toJson());
    }
  }

  return std::nullopt;
}

PostingOutcome PostingRun::write() noexcept
{
  const Result<JournalEntryWriteData> journalEntryWrite = getJournalEntryWrite();
  if (!journalEntryWrite.value)
  {
    return getOutcome(PostingResult::Invalid, journalEntryWrite.error);
  }

  const boxpp::StorageResult<WrittenJournalEntryData> written = tx_.writeJournalEntry(*journalEntryWrite.value);
  const WrittenJournalEntryData* const ids                    = valueOf(written);
  if (!ids)
  {
    return answerToFailedInsert(errorOf(written));
  }

  if (const std::optional<PostingOutcome> answer = recordPostedTransfers(ids->transfer_ids()))
  {
    return *answer;
  }

  for (const Account& account : closeAfter_)
  {
    if (const AccountId* const id = boxpp::valueAt(ids_, account))
    {
      closed_.insert(*id);
    }
  }

  return posted(ids->journal_entry_id());
}

Result<JournalEntryWriteData> PostingRun::getJournalEntryWrite() const noexcept
{
  const Result<NewJournalEntryData> newJournalEntry = getNewJournalEntry();
  if (!newJournalEntry.value)
  {
    return Result<JournalEntryWriteData>::fail("journal entry: " + newJournalEntry.error);
  }

  std::vector<JournalEntryLink> links = spec_.links();
  for (const JournalEntryId& target : spec_.acts_on())
  {
    const Result<JournalEntryLink> actedOnLink = getActedOnLink(target);
    if (!actedOnLink.value)
    {
      return Result<JournalEntryWriteData>::fail(actedOnLink.error);
    }

    links.push_back(*actedOnLink.value);
  }

  std::vector<TransferWriteData> transfers;
  std::uint64_t transferIndex = 0;
  for (const TransferLine& transferLine : transfers_)
  {
    const AccountId* const fromId      = boxpp::valueAt(ids_, transferLine.from());
    const AccountId* const toId        = boxpp::valueAt(ids_, transferLine.to());
    const PostingLegData* const debit  = boxpp::elementAt(legs_, 2 * transferIndex);
    const PostingLegData* const credit = boxpp::elementAt(legs_, 2 * transferIndex + 1);
    if (!fromId || !toId || !debit || !credit)
    {
      return Result<JournalEntryWriteData>::fail("a transfer on an undeclared account, or postings out of step with the transfers");
    }

    const Result<TransferWriteData> transfer = asResult(TransferWriteDataValidator::create({
      .from_account_id = *fromId,
      .to_account_id   = *toId,
      .amount          = transferLine.amount(),
      .group_ref       = transferLine.group_ref(),
      .debit           = *debit,
      .credit          = *credit,
    }));

    if (!transfer.value)
    {
      return Result<JournalEntryWriteData>::fail("transfer: " + transfer.error);
    }

    transfers.push_back(*transfer.value);
    ++transferIndex;
  }

  const Result<std::vector<AccountWriteData>> accountWrites = getAccountWrites();
  if (!accountWrites.value)
  {
    return Result<JournalEntryWriteData>::fail(accountWrites.error);
  }

  return asResult(JournalEntryWriteDataValidator::create({
    .journal_entry = *newJournalEntry.value,
    .links         = std::move(links),
    .transfers     = std::move(transfers),
    .accounts      = *accountWrites.value,
  }));
}

Result<std::vector<AccountWriteData>> PostingRun::getAccountWrites() const noexcept
{
  // Every account a transfer moves, at its state after the journal entry; then every account the
  // journal entry closes that no transfer moved, as it was locked.
  std::vector<AccountWriteData> accounts;
  std::set<Account> written;
  for (const auto& [account, after] : accountsAfter_)
  {
    const AccountData* const locked = boxpp::valueAt(lockedStates_, account);
    if (!locked)
    {
      return Result<std::vector<AccountWriteData>>::fail("a transfer on an undeclared account: " + account.toJson());
    }

    accounts.push_back(expectValid(AccountWriteDataValidator::create({
                                     .account_id   = after.id(),
                                     .balance      = after.balance(),
                                     .seq          = after.seq(),
                                     .expected_seq = locked->seq(),
                                     .close        = std::find(closeAfter_.begin(), closeAfter_.end(), account) != closeAfter_.end(),
                                   }),
                                   "an account's write"));

    written.insert(account);
  }

  for (const Account& account : closeAfter_)
  {
    const AccountData* const locked = boxpp::valueAt(lockedStates_, account);
    if (!locked)
    {
      return Result<std::vector<AccountWriteData>>::fail("closes an undeclared account: " + account.toJson());
    }

    if (written.insert(account).second)
    {
      accounts.push_back(expectValid(AccountWriteDataValidator::create({
                                       .account_id   = locked->id(),
                                       .balance      = locked->balance(),
                                       .seq          = locked->seq(),
                                       .expected_seq = locked->seq(),
                                       .close        = true,
                                     }),
                                     "an account's close"));
    }
  }

  return Result<std::vector<AccountWriteData>>::of(std::move(accounts));
}

std::optional<PostingOutcome> PostingRun::recordPostedTransfers(const std::vector<TransferId>& transferIds) noexcept
{
  if (transferIds.size() != transfers_.size())
  {
    return getStorageOutcome(storageError(boxpp::StorageErrorType::Unavailable, "the storage answered a transfer id per transfer it wasn't given"));
  }

  postedTransfers_.reserve(transfers_.size());
  for (std::uint64_t index = 0; index < transfers_.size(); ++index)
  {
    const TransferLine& transferLine = transfers_.at(index);
    const AccountId* const fromId    = boxpp::valueAt(ids_, transferLine.from());
    const AccountId* const toId      = boxpp::valueAt(ids_, transferLine.to());
    if (!fromId || !toId)
    {
      return getOutcome(PostingResult::Invalid, "a transfer on an undeclared account");
    }

    const Result<PostedTransfer> postedTransfer = asResult(PostedTransferValidator::create({
      .from            = transferLine.from(),
      .to              = transferLine.to(),
      .amount          = transferLine.amount(),
      .group_ref       = transferLine.group_ref(),
      .id              = transferIds.at(index),
      .from_account_id = *fromId,
      .to_account_id   = *toId,
    }));

    if (!postedTransfer.value)
    {
      return getOutcome(PostingResult::Invalid, "transfer: " + postedTransfer.error);
    }

    postedTransfers_.push_back(*postedTransfer.value);
  }

  return std::nullopt;
}

Result<NewJournalEntryData> PostingRun::getNewJournalEntry() const noexcept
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

PostingOutcome PostingRun::answerToFailedInsert(const boxpp::StorageError& failure) noexcept
{
  // A concurrent twin committed the same key (or reversal) first: answer as it did.
  if (failure.type() == boxpp::StorageErrorType::Duplicate)
  {
    const boxpp::StorageResult<std::optional<PostingOutcome>> postedBefore = getPostedBefore();
    const std::optional<PostingOutcome>* const twinAnswer                  = valueOf(postedBefore);
    if (!twinAnswer)
    {
      return getStorageOutcome(errorOf(postedBefore));
    }

    if (*twinAnswer)
    {
      return **twinAnswer;
    }
  }

  return getStorageOutcome(failure);
}

PostingOutcome PostingRun::posted(const JournalEntryId& journalEntryId) const noexcept
{
  std::vector<AccountBalance> balances;
  balances.reserve(accountsAfter_.size());
  for (const auto& [account, after] : accountsAfter_)
  {
    balances.push_back(getBalanceOfAccount(after, closed_.find(after.id()) != closed_.end()));
  }

  return getOutcomeOf({
    .result           = PostingResult::Posted,
    .journal_entry_id = journalEntryId,
    .balances         = std::move(balances),
    .transfers        = postedTransfers_,
  });
}

} // namespace ledger
