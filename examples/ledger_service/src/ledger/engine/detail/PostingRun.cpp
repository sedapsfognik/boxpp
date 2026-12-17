#include "ledger/engine/detail/PostingRun.hpp"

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
#include "ledger/core/AsCents.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/RequestHash.hpp"
#include "ledger/engine/detail/LockedView.hpp"
#include "ledger/engine/detail/PostingOutcomes.hpp"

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
           ? outcome(PostingResult::IdempotencyConflict, "idempotency key " + key.value() + " was used for a different request", before)
           : outcome(PostingResult::AlreadyPosted, {}, before);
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
  const boxpp::StorageResult<std::optional<JournalEntryHeaderData>> found = tx.findByIdempotencyKey(key);
  const std::optional<JournalEntryHeaderData>* const header               = valueOf(found);
  if (!header)
  {
    return boxpp::StorageResult<std::optional<PostingOutcome>>::ofError(errorOf(found));
  }

  if (!*header)
  {
    return boxpp::StorageResult<std::optional<PostingOutcome>>::of(std::nullopt);
  }

  return boxpp::StorageResult<std::optional<PostingOutcome>>::of(answerToKeyUsedBefore(key, (*header)->id(), (*header)->request_hash(), requestHash));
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
boxpp::StorageResult<std::vector<JournalEntryId>> actorsOf(StorageTx& tx, const JournalEntryId& id) noexcept
{
  const Result<JournalEntryLink> link = actedOnLink(id);
  if (!link.value)
  {
    return boxpp::StorageResult<std::vector<JournalEntryId>>::ofError(boxpp::StorageErrorType::Unavailable, link.error);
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

  // One call: every account resolved (created where new) and locked in ascending id order, and with
  // a key, the journal entry already posted under it, read under those locks (one round trip on
  // PostgreSQL).
  const std::vector<Account> accounts(declared.begin(), declared.end());
  const boxpp::StorageResult<LockedAccountsData> locked = lockAccounts(tx_, accounts, spec_.idempotency_key());
  const LockedAccountsData* const lockedData            = valueOf(locked);
  if (!lockedData)
  {
    return storageOutcome(errorOf(locked));
  }

  postedUnderKey_                                  = lockedData->posted_before();
  const std::vector<AccountData>* const lockedRows = &lockedData->accounts();
  if (lockedRows->size() != accounts.size())
  {
    return outcome(PostingResult::Unavailable, "resolveAndLockAccounts returned the wrong number of rows");
  }

  for (std::uint64_t index = 0; index < accounts.size(); ++index)
  {
    const AccountData& state = lockedRows->at(index);
    ids_.emplace(accounts.at(index), state.id());
    lockedStates_.emplace(accounts.at(index), state);
  }

  return std::nullopt;
}

boxpp::StorageResult<std::optional<PostingOutcome>> PostingRun::postedBefore() noexcept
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

  return reversedBefore();
}

boxpp::StorageResult<std::optional<PostingOutcome>> PostingRun::reversedBefore() noexcept
{
  if (reverses_)
  {
    const boxpp::StorageResult<std::optional<JournalEntryId>> reversal = tx_.findReversalOf(*reverses_);
    const std::optional<JournalEntryId>* const reversed                = valueOf(reversal);
    if (!reversed)
    {
      return boxpp::StorageResult<std::optional<PostingOutcome>>::ofError(errorOf(reversal));
    }

    if (*reversed)
    {
      return boxpp::StorageResult<std::optional<PostingOutcome>>::of(outcome(PostingResult::AlreadyPosted, {}, **reversed));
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

  const boxpp::StorageResult<std::optional<PostingOutcome>> before = reversedBefore();
  const std::optional<PostingOutcome>* const answer                = valueOf(before);
  if (!answer)
  {
    return storageOutcome(errorOf(before));
  }

  return *answer;
}

std::optional<PostingOutcome> PostingRun::checkActedOn() noexcept
{
  if (reverses_)
  {
    const boxpp::StorageResult<std::vector<JournalEntryId>> actors = actorsOf(tx_, *reverses_);
    const std::vector<JournalEntryId>* const found                 = valueOf(actors);
    if (!found)
    {
      return storageOutcome(errorOf(actors));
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
  const boxpp::StorageResult<std::optional<JournalEntryData>> read = tx_.loadJournalEntry(target);
  const std::optional<JournalEntryData>* const loaded              = valueOf(read);
  if (!loaded)
  {
    return storageOutcome(errorOf(read));
  }

  if (!*loaded)
  {
    return outcome(PostingResult::Invalid, "no journal entry " + target.toString() + " to act on");
  }

  const boxpp::StorageResult<std::optional<JournalEntryId>> reversal = tx_.findReversalOf(target);
  const std::optional<JournalEntryId>* const reversed                = valueOf(reversal);
  if (!reversed)
  {
    return storageOutcome(errorOf(reversal));
  }

  if (*reversed)
  {
    return outcome(PostingResult::PreconditionFailed, "journal entry " + target.toString() + " was reversed by journal entry " + (**reversed).toString());
  }

  const boxpp::StorageResult<std::vector<JournalEntryId>> actors = actorsOf(tx_, target);
  const std::vector<JournalEntryId>* const found                 = valueOf(actors);
  if (!found)
  {
    return storageOutcome(errorOf(actors));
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
    if (const std::optional<std::string> error = catalog_.checkTransfer(operationDef_, transferLine, reverses_.has_value()))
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
      return outcome(PostingResult::Invalid, "closes an undeclared account: " + account.toJson());
    }

    if (state->balance().value() != 0)
    {
      return outcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + account.toJson());
    }

    if (state->status_id() == AccountStatus::Open && std::find(closed.begin(), closed.end(), account) == closed.end())
    {
      if (const boxpp::StorageResult<void> failure = tx_.closeAccount(*id); !failure.ok())
      {
        return storageOutcome(errorOf(failure));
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
        return outcome(PostingResult::Invalid, "a transfer on an undeclared account: " + account->toJson());
      }

      if (state->status_id() != AccountStatus::Open)
      {
        return outcome(PostingResult::AccountClosed, "ledger account closed: " + account->toJson());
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
      return outcome(PostingResult::Invalid, "unknown account type: " + transferLine.from().toJson());
    }

    if (debited.value->balance().value() < 0 && !fromType->allow_negative())
    {
      return outcome(PostingResult::InsufficientFunds, "insufficient funds on " + fromType->code().value() + " (" + transferLine.from().toJson() + ")");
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
      return outcome(PostingResult::Invalid, "unknown account type: " + account.toJson());
    }

    if (after.balance().value() < 0 && !type->allow_negative())
    {
      return outcome(PostingResult::InsufficientFunds, "insufficient funds on " + type->code().value() + " (" + account.toJson() + ")");
    }
  }

  for (const Account& account : closeAfter_)
  {
    const AccountData* const after = boxpp::valueAt(accountsAfter_, account);
    const AccountData* const state = boxpp::valueAt(lockedStates_, account);
    const AccountData* const last  = after ? after : state;
    if (!last)
    {
      return outcome(PostingResult::Invalid, "closes an undeclared account: " + account.toJson());
    }

    if (last->balance().value() != 0)
    {
      return outcome(PostingResult::PreconditionFailed, "account to close would keep a balance: " + account.toJson());
    }
  }

  return std::nullopt;
}

PostingOutcome PostingRun::write() noexcept
{
  const Result<JournalEntryWriteData> write = journalEntryWrite();
  if (!write.value)
  {
    return outcome(PostingResult::Invalid, write.error);
  }

  const boxpp::StorageResult<WrittenJournalEntryData> written = tx_.writeJournalEntry(*write.value);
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

Result<JournalEntryWriteData> PostingRun::journalEntryWrite() const noexcept
{
  const Result<NewJournalEntryData> journalEntry = newJournalEntry();
  if (!journalEntry.value)
  {
    return Result<JournalEntryWriteData>::fail("journal entry: " + journalEntry.error);
  }

  std::vector<JournalEntryLink> links = spec_.links();
  for (const JournalEntryId& target : spec_.acts_on())
  {
    const Result<JournalEntryLink> link = actedOnLink(target);
    if (!link.value)
    {
      return Result<JournalEntryWriteData>::fail(link.error);
    }

    links.push_back(*link.value);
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

  const Result<std::vector<AccountWriteData>> accounts = accountWrites();
  if (!accounts.value)
  {
    return Result<JournalEntryWriteData>::fail(accounts.error);
  }

  return asResult(JournalEntryWriteDataValidator::create({
    .journal_entry = *journalEntry.value,
    .links         = std::move(links),
    .transfers     = std::move(transfers),
    .accounts      = *accounts.value,
  }));
}

Result<std::vector<AccountWriteData>> PostingRun::accountWrites() const noexcept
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
    return storageOutcome(storageError(boxpp::StorageErrorType::Unavailable, "the storage answered a transfer id per transfer it wasn't given"));
  }

  postedTransfers_.reserve(transfers_.size());
  for (std::uint64_t index = 0; index < transfers_.size(); ++index)
  {
    const TransferLine& transferLine = transfers_.at(index);
    const AccountId* const fromId    = boxpp::valueAt(ids_, transferLine.from());
    const AccountId* const toId      = boxpp::valueAt(ids_, transferLine.to());
    if (!fromId || !toId)
    {
      return outcome(PostingResult::Invalid, "a transfer on an undeclared account");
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
      return outcome(PostingResult::Invalid, "transfer: " + postedTransfer.error);
    }

    postedTransfers_.push_back(*postedTransfer.value);
  }

  return std::nullopt;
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

PostingOutcome PostingRun::answerToFailedInsert(const boxpp::StorageError& failure) noexcept
{
  // A concurrent twin committed the same key (or reversal) first: answer as it did.
  if (failure.type() == boxpp::StorageErrorType::Duplicate)
  {
    const boxpp::StorageResult<std::optional<PostingOutcome>> twin = postedBefore();
    const std::optional<PostingOutcome>* const twinAnswer          = valueOf(twin);
    if (!twinAnswer)
    {
      return storageOutcome(errorOf(twin));
    }

    if (*twinAnswer)
    {
      return **twinAnswer;
    }
  }

  return storageOutcome(failure);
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
