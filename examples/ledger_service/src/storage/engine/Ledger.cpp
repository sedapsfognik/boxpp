#include "storage/engine/Ledger.hpp"

#include "AccountDataValidator.hpp"
#include "JournalEntryDraftValidator.hpp"
#include "TransferLineValidator.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/AsResult.hpp"
#include "logic/core/Catalog.hpp"
#include "storage/engine/detail/PostingOutcomes.hpp"
#include "storage/engine/detail/PostingRun.hpp"

#include <map>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/Fatal.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace ledger
{

namespace
{

// The words of an outcome (its refusal), or "".
std::string wordsOf(const PostingOutcome& answer) noexcept
{
  return answer.error() ? answer.error()->value() : std::string();
}

std::string notReady(const std::shared_ptr<const Catalog>& catalog) noexcept
{
  if (!catalog)
  {
    return "the ledger has no catalog";
  }

  if (!catalog->ok())
  {
    const std::string* const first = boxpp::firstOf(catalog->errors());
    return "the ledger's catalog has errors: " + (first ? *first : std::string("(none listed)"));
  }

  return "the ledger has no storage";
}

// The answer of a self-contained call whose database stayed busy through every attempt.
PostingOutcome exhausted(const std::uint32_t maxRetries, const std::string& why) noexcept
{
  return outcome(PostingResult::Unavailable, "the database stayed busy through " + std::to_string(maxRetries) + " attempts: " + why);
}

// Every account the transfers of a stored journal entry move, by id, read inside `tx`. An account
// that isn't there is a failure: the journal entry references a missing account.
boxpp::StorageResult<std::map<AccountId, Account>> accountsOfTransfers(StorageTx& tx, const JournalEntryData& journalEntry) noexcept
{
  std::map<AccountId, Account> accounts;
  for (const TransferData& transfer : journalEntry.transfers())
  {
    for (const AccountId& accountId : {transfer.from_account_id(), transfer.to_account_id()})
    {
      if (accounts.find(accountId) != accounts.end())
      {
        continue;
      }

      const boxpp::StorageResult<std::optional<AccountData>> read = tx.loadAccount(accountId);
      const std::optional<AccountData>* const row                 = valueOf(read);
      if (!row)
      {
        return boxpp::StorageResult<std::map<AccountId, Account>>::ofError(errorOf(read));
      }

      if (!*row)
      {
        return boxpp::StorageResult<std::map<AccountId, Account>>::ofError(
          boxpp::StorageErrorType::Unavailable, "journal entry " + journalEntry.id().toString() + " references a missing account " + accountId.toString());
      }

      accounts.emplace(accountId, AccountDataValidator::toAccount(**row));
    }
  }

  return boxpp::StorageResult<std::map<AccountId, Account>>::of(std::move(accounts));
}

// closeAccount() inside its transaction: the account `id`, locked, closed if it holds nothing.
PostingOutcome closeIfEmpty(StorageTx& tx, const AccountId& id) noexcept
{
  const boxpp::StorageResult<std::vector<AccountData>> locked = tx.lockAccounts({id});
  const std::vector<AccountData>* const rows                  = valueOf(locked);
  if (!rows)
  {
    return storageOutcome(errorOf(locked));
  }

  const AccountData* const state = boxpp::firstOf(*rows);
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
    return outcome(PostingResult::PreconditionFailed, "the account holds " + state->balance().toString());
  }

  if (const boxpp::StorageResult<void> failure = tx.closeAccount(id); !failure.ok())
  {
    return storageOutcome(errorOf(failure));
  }

  return outcome(PostingResult::Posted);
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

Storage* Ledger::liveStorage() const noexcept
{
  return ready() ? storage_.get() : nullptr;
}

// A dead transaction is retried up to max_retries times; a database that fails, or stays busy
// through every retry, is Unavailable.
PostingOutcome Ledger::withRetries(const std::function<PostingOutcome(StorageTx&)>& postOnce) noexcept
{
  Storage* const storage = liveStorage();
  if (!storage)
  {
    return outcome(PostingResult::Invalid, notReady(catalog_));
  }

  const std::uint32_t maxRetries = options_.max_retries();
  for (std::uint32_t attempt = 1;; ++attempt)
  {
    const bool lastAttempt                                       = attempt >= maxRetries;
    const boxpp::StorageResult<std::unique_ptr<StorageTx>> began = storage->begin();
    const std::unique_ptr<StorageTx>* const opened               = valueOf(began);
    StorageTx* const tx                                          = opened ? opened->get() : nullptr;
    if (!tx)
    {
      const boxpp::StorageError failure = errorOf(began);
      if (failure.type() != boxpp::StorageErrorType::Retryable)
      {
        return storageOutcome(failure);
      }

      if (lastAttempt)
      {
        return exhausted(maxRetries, failure.message());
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

    const boxpp::StorageResult<void> committed = tx->commit();
    if (committed.ok())
    {
      return answer;
    }

    const boxpp::StorageError commitFailure = errorOf(committed);
    if (commitFailure.type() != boxpp::StorageErrorType::Retryable)
    {
      return storageOutcome(commitFailure);
    }

    if (lastAttempt)
    {
      return exhausted(maxRetries, commitFailure.message());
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
  const boxpp::StorageResult<std::optional<JournalEntryData>> loaded = tx.loadJournalEntry(id);
  const std::optional<JournalEntryData>* const found                 = valueOf(loaded);
  if (!found)
  {
    return storageOutcome(errorOf(loaded));
  }

  if (!*found)
  {
    return outcome(PostingResult::Invalid, "no journal entry " + id.toString());
  }

  const JournalEntryData& original = **found;
  if (original.reverses_journal_entry_id())
  {
    return outcome(PostingResult::Invalid, "a reversal can't be reversed");
  }

  const boxpp::StorageResult<std::map<AccountId, Account>> read = accountsOfTransfers(tx, original);
  const std::map<AccountId, Account>* const accounts            = valueOf(read);
  if (!accounts)
  {
    return storageOutcome(errorOf(read));
  }

  // Every transfer the other way: the same amount from its to account back to its from account.
  std::vector<TransferLine> transfers;
  for (const TransferData& storedTransfer : original.transfers())
  {
    const Account* const from = boxpp::valueAt(*accounts, storedTransfer.to_account_id());
    const Account* const to   = boxpp::valueAt(*accounts, storedTransfer.from_account_id());
    if (!from || !to)
    {
      return outcome(PostingResult::Unavailable, "journal entry " + id.toString() + ": an account of its transfers wasn't loaded");
    }

    const Result<TransferLine> mirrored = asResult(TransferLineValidator::create({
      .from      = *from,
      .to        = *to,
      .amount    = storedTransfer.amount(),
      .group_ref = storedTransfer.group_ref(),
    }));

    if (!mirrored.value)
    {
      return outcome(PostingResult::Invalid, "journal entry " + id.toString() + ": " + mirrored.error);
    }

    transfers.push_back(*mirrored.value);
  }

  const Result<IdempotencyKey> key = asResult(IdempotencyKey::create("reverse:" + id.toString()));
  if (!key.value)
  {
    return outcome(PostingResult::Invalid, "reversal: " + key.error);
  }

  const Result<JournalEntryDraft> draft = asResult(JournalEntryDraftValidator::create({
    .operation_id      = original.operation_id(),
    .operation_version = original.operation_version(),
    .reason_id         = reason,
    .idempotency_key   = *key.value,
    .actor             = actor,
    .comment           = comment,
    .links             = original.links(),
    .transfers         = std::move(transfers),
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

  if (const std::optional<std::string> error = catalog->check(spec, options_.service(), reverses.has_value()))
  {
    return outcome(PostingResult::Invalid, *error);
  }

  const LedgerOperationDef* const operationDef = catalog->operationDef(JournalEntryDraftValidator::toLedgerOperationRef(spec));
  if (!operationDef)
  {
    return outcome(PostingResult::Invalid, "unknown operation");
  }

  return PostingRun(tx, *catalog, *operationDef, spec, options_.service(), reverses).run();
}

PostingResult Ledger::closeAccount(const Account& account) noexcept
{
  Storage* const storage = liveStorage();
  if (!storage)
  {
    return PostingResult::Invalid;
  }

  const boxpp::StorageResult<std::optional<AccountData>> read = storage->findAccount(account);
  const std::optional<AccountData>* const found               = valueOf(read);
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
             return closeIfEmpty(tx, id);
           })
    .result();
}

boxpp::StorageResult<Cents> Ledger::balanceOf(const Account& account) const noexcept
{
  Storage* const storage = liveStorage();
  if (!storage)
  {
    return boxpp::StorageResult<Cents>::ofError(boxpp::StorageErrorType::Unavailable, notReady(catalog_));
  }

  const boxpp::StorageResult<std::optional<AccountData>> read = storage->findAccount(account);
  const std::optional<AccountData>* const found               = valueOf(read);
  if (!found)
  {
    return boxpp::StorageResult<Cents>::ofError(errorOf(read));
  }

  return boxpp::StorageResult<Cents>::of(*found ? (*found)->balance() : asCents(0));
}

boxpp::StorageResult<std::optional<AccountData>> Ledger::account(const Account& account) const noexcept
{
  Storage* const storage = liveStorage();
  if (!storage)
  {
    return boxpp::StorageResult<std::optional<AccountData>>::ofError(boxpp::StorageErrorType::Unavailable, notReady(catalog_));
  }

  return storage->findAccount(account);
}

boxpp::StorageResult<std::vector<AccountData>>
Ledger::balancesOf(const OwnerType ownerType, const OwnerId& owner, const std::optional<MoneyConfig>& moneyConfig) const noexcept
{
  Storage* const storage = liveStorage();
  if (!storage)
  {
    return boxpp::StorageResult<std::vector<AccountData>>::ofError(boxpp::StorageErrorType::Unavailable, notReady(catalog_));
  }

  std::vector<AccountType> types;
  for (const auto& [id, definition] : catalog().accountTypes())
  {
    if (definition.owner_type_id() == ownerType)
    {
      types.push_back(id);
    }
  }

  if (types.empty())
  {
    return boxpp::StorageResult<std::vector<AccountData>>::of({});
  }

  const boxpp::StorageResult<std::vector<AccountData>> read = storage->accountsOfOwner(owner, types);
  const std::vector<AccountData>* const accounts            = valueOf(read);
  if (!accounts)
  {
    return boxpp::StorageResult<std::vector<AccountData>>::ofError(errorOf(read));
  }

  std::vector<AccountData> matching;
  for (const AccountData& account : *accounts)
  {
    if (!moneyConfig || inMoneyConfig(account, *moneyConfig))
    {
      matching.push_back(account);
    }
  }

  return boxpp::StorageResult<std::vector<AccountData>>::of(std::move(matching));
}

boxpp::StorageResult<std::optional<JournalEntryId>>
Ledger::latestJournalEntryOf(const OwnerId& owner, const AccountType type, const LedgerOperation ledgerOperation) const noexcept
{
  Storage* const storage = liveStorage();
  if (!storage)
  {
    return boxpp::StorageResult<std::optional<JournalEntryId>>::ofError(boxpp::StorageErrorType::Unavailable, notReady(catalog_));
  }

  const boxpp::StorageResult<std::vector<AccountData>> read = storage->accountsOfOwner(owner, {type});
  const std::vector<AccountData>* const accounts            = valueOf(read);
  if (!accounts)
  {
    return boxpp::StorageResult<std::optional<JournalEntryId>>::ofError(errorOf(read));
  }

  std::vector<AccountId> ids;
  ids.reserve(accounts->size());
  for (const AccountData& account : *accounts)
  {
    ids.push_back(account.id());
  }

  return storage->latestJournalEntryOf(ids, ledgerOperation);
}

boxpp::StorageResult<std::optional<JournalEntryData>> Ledger::journalEntry(const JournalEntryId& id) const noexcept
{
  Storage* const storage = liveStorage();
  if (!storage)
  {
    return boxpp::StorageResult<std::optional<JournalEntryData>>::ofError(boxpp::StorageErrorType::Unavailable, notReady(catalog_));
  }

  return storage->journalEntry(id);
}

boxpp::StorageResult<std::vector<JournalEntryData>> Ledger::journalEntriesByLink(const JournalEntryLink& link) const noexcept
{
  Storage* const storage = liveStorage();
  if (!storage)
  {
    return boxpp::StorageResult<std::vector<JournalEntryData>>::ofError(boxpp::StorageErrorType::Unavailable, notReady(catalog_));
  }

  const boxpp::StorageResult<std::vector<JournalEntryId>> read = storage->journalEntriesByLink(link);
  const std::vector<JournalEntryId>* const ids                 = valueOf(read);
  if (!ids)
  {
    return boxpp::StorageResult<std::vector<JournalEntryData>>::ofError(errorOf(read));
  }

  std::vector<JournalEntryData> journalEntries;
  journalEntries.reserve(ids->size());
  for (const JournalEntryId& id : *ids)
  {
    const boxpp::StorageResult<std::optional<JournalEntryData>> entry = storage->journalEntry(id);
    const std::optional<JournalEntryData>* const found                = valueOf(entry);
    if (!found)
    {
      return boxpp::StorageResult<std::vector<JournalEntryData>>::ofError(errorOf(entry));
    }

    if (*found)
    {
      journalEntries.push_back(**found);
    }
  }

  return boxpp::StorageResult<std::vector<JournalEntryData>>::of(std::move(journalEntries));
}

} // namespace ledger
