#include "generated/cpp/models/JournalEntryValidator.hpp"
#include "generated/cpp/models/PostingLineValidator.hpp"
#include "generated/cpp/models/TransferLineValidator.hpp"
#include "generated/cpp/models/storage/AccountDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "service/LedgerService.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// A read, as the API's models: the engine's reads return the stored `…Data` models, and an
// AccountBalance or an Account is the stored AccountData's ancestor. A database that is down or
// busy is Unavailable (the endpoints' 503), as is a stored row the API can't show (only a corrupt
// database, or a bug, makes one: logged).
// A journal entry that isn't there is NotFound (404).

namespace
{

// The transfers of a stored journal entry, their accounts named by what they are. Every account
// of the transfers is in `accounts`.
std::vector<TransferLine> transferLines(const JournalEntryData& getJournalEntry, const std::map<ledger::AccountId, Account>& accounts) noexcept
{
  std::vector<TransferLine> lines;
  for (const TransferData& transfer : journalEntry.transfers())
  {
    lines.push_back(ledger::expectValid(TransferLineValidator::create({
                                          .from      = accounts.at(transfer.from_account_id()),
                                          .to        = accounts.at(transfer.to_account_id()),
                                          .amount    = transfer.amount(),
                                          .group_ref = transfer.group_ref(),
                                        }),
                                        "a stored transfer's line"));
  }

  return lines;
}

// The postings of a stored journal entry, their accounts named by what they are, added to
// `postings`. Every posting's account is one of its transfers' (`accounts`); why the entry can't be
// shown when one isn't (the caller logs it: only a corrupt database makes one), or nullopt.
std::optional<std::string> addPostingLines(const JournalEntryData& stored,
                                           const std::string& named,
                                           const std::map<ledger::AccountId, Account>& accounts,
                                           std::vector<PostingLine>& postings) noexcept
{
  for (const PostingData& posting : stored.postings())
  {
    const auto account = accounts.find(posting.account_id());
    if (account == accounts.end())
    {
      return named + " posts to account " + posting.account_id().toString() + " outside its transfers";
    }

    postings.push_back(ledger::expectValid(PostingLineValidator::create({
                                             .account       = account->second,
                                             .seq           = posting.seq(),
                                             .amount        = posting.amount(),
                                             .balance_after = posting.balance_after(),
                                           }),
                                           "a stored posting's line"));
  }

  return std::nullopt;
}

// The API's journal entry from the stored one, its transfers and postings naming accounts by what
// they are. The stored journal entry is a valid model, so its fields already have the API's types.
JournalEntry
getJournalEntryAnswer(const JournalEntryData& stored, const std::map<ledger::AccountId, Account>& accounts, const std::vector<PostingLine>& postings) noexcept
{
  return ledger::expectValid(JournalEntryValidator::create({
                               .operation_id              = stored.operation_id(),
                               .operation_version         = stored.operation_version(),
                               .reason_id                 = stored.reason_id(),
                               .service                   = stored.service(),
                               .idempotency_key           = stored.idempotency_key(),
                               .reverses_journal_entry_id = stored.reverses_journal_entry_id(),
                               .actor                     = stored.actor(),
                               .comment                   = stored.comment(),
                               .id                        = stored.id(),
                               .transfers                 = transferLines(stored, accounts),
                               .postings                  = postings,
                             }),
                             "a stored journal entry");
}

} // namespace

boxpp::ServiceResult<JournalEntry> LedgerService::getJournalEntry(const ledger_api::JournalEntryId& id) noexcept
{
  const std::string named                                                  = "journal entry " + id.toString();
  const boxpp::StorageResult<std::optional<JournalEntryData>> journalEntry = getEngine().getJournalEntry(id);
  const std::optional<JournalEntryData>* const found                       = boxpp::valueOf(journalEntry);
  if (!found)
  {
    return boxpp::ServiceResult<JournalEntry>::ofError(boxpp::unavailable(getStorageErrorText(boxpp::errorOf(journalEntry))));
  }

  if (!*found)
  {
    return boxpp::ServiceResult<JournalEntry>::ofError(boxpp::notFound("no " + named));
  }

  const JournalEntryData& stored = **found;
  std::map<ledger::AccountId, Account> accounts;
  if (const std::optional<std::string> readTransferAccounts = getReadTransferAccounts(stored, named, accounts))
  {
    return boxpp::ServiceResult<JournalEntry>::ofError(boxpp::unavailable(*readTransferAccounts));
  }

  std::vector<PostingLine> postings;
  if (const std::optional<std::string> corrupt = addPostingLines(stored, named, accounts, postings))
  {
    return boxpp::ServiceResult<JournalEntry>::ofError(boxpp::unavailable(logCorrupt(*corrupt)));
  }

  return boxpp::ServiceResult<JournalEntry>::of(getJournalEntryAnswer(stored, accounts, postings));
}

std::optional<std::string>
LedgerService::getReadTransferAccounts(const JournalEntryData& stored, const std::string& named, std::map<ledger::AccountId, Account>& accounts) noexcept
{
  for (const TransferData& transfer : stored.transfers())
  {
    for (const ledger::AccountId& accountId : {transfer.from_account_id(), transfer.to_account_id()})
    {
      if (accounts.find(accountId) != accounts.end())
      {
        continue;
      }

      const boxpp::StorageResult<std::optional<AccountData>> storedAccount = getStoredAccount(accountId);
      const std::optional<AccountData>* const account                      = boxpp::valueOf(storedAccount);
      if (!account)
      {
        return getStorageErrorText(boxpp::errorOf(storedAccount));
      }

      if (!*account)
      {
        return logCorrupt(named + " names account " + accountId.toString() + ", which isn't stored");
      }

      accounts.emplace(accountId, AccountDataValidator::toAccount(**account));
    }
  }

  return std::nullopt;
}
