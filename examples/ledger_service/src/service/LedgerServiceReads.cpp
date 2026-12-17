#include "generated/cpp/models/JournalEntryValidator.hpp"
#include "generated/cpp/models/PlayerBalancesValidator.hpp"
#include "generated/cpp/models/PostingLineValidator.hpp"
#include "generated/cpp/models/TransferLineValidator.hpp"
#include "generated/cpp/models/WithdrawalRevisionValidator.hpp"
#include "generated/cpp/models/storage/AccountDataValidator.hpp"
#include "generated/cpp/types/OwnerId.hpp"
#include "logic/core/ExpectValid.hpp"
#include "service/LedgerService.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <spdlog/spdlog.h>

// The reads, as the API's models: the engine's reads return the stored `…Data` models, and an
// AccountBalance or an Account is the stored AccountData's ancestor. A database that is down or
// busy is Unavailable (the endpoints' 503), as is a stored row the API can't show (only a corrupt
// database, or a bug, makes one: logged); a journal entry that isn't there is NotFound (404).

namespace
{

// A stored row the API can't show, logged; the words of the answer.
std::string logCorrupt(const std::string& what) noexcept
{
  spdlog::error("[ledger] {}", what);
  return what;
}

// The transfers of a stored journal entry, their accounts named by what they are. Every account
// of the transfers is in `accounts`.
std::vector<TransferLine> transferLines(const JournalEntryData& journalEntry, const std::map<ledger::AccountId, Account>& accounts) noexcept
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
// shown when one isn't, or nullopt.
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
      return logCorrupt(named + " posts to account " + posting.account_id().toString() + " outside its transfers");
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
journalEntryAnswer(const JournalEntryData& stored, const std::map<ledger::AccountId, Account>& accounts, const std::vector<PostingLine>& postings) noexcept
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

boxpp::ServiceResult<PlayerBalances> LedgerService::playerBalances(const ledger_api::PlayerId& player) noexcept
{
  const std::optional<ledger_api::OwnerId> owner = ledger_api::OwnerId::create(player.value()).value;
  if (!owner)
  {
    return boxpp::ServiceResult<PlayerBalances>::ofError(boxpp::unavailable(logCorrupt("player " + player.toString() + " is no OwnerId")));
  }

  const boxpp::StorageResult<std::vector<AccountData>> read = engine().balancesOf(ledger::OwnerType::Player, *owner);
  const std::vector<AccountData>* const accounts            = boxpp::valueOf(read);
  if (!accounts)
  {
    return boxpp::ServiceResult<PlayerBalances>::ofError(boxpp::unavailable(storageErrorText(boxpp::errorOf(read))));
  }

  std::vector<AccountBalance> balances;
  balances.reserve(accounts->size());
  for (const AccountData& account : *accounts)
  {
    balances.push_back(AccountDataValidator::toAccountBalance(account));
  }

  return boxpp::ServiceResult<PlayerBalances>::of(ledger::expectValid(PlayerBalancesValidator::create({
                                                                        .player_id = player,
                                                                        .accounts  = balances,
                                                                      }),
                                                                      "a player's balances"));
}

boxpp::ServiceResult<WithdrawalRevision> LedgerService::playerWithdrawalRevision(const ledger_api::PlayerId& player) noexcept
{
  const std::optional<ledger_api::OwnerId> owner = ledger_api::OwnerId::create(player.value()).value;
  if (!owner)
  {
    return boxpp::ServiceResult<WithdrawalRevision>::ofError(boxpp::unavailable(logCorrupt("player " + player.toString() + " is no OwnerId")));
  }

  const boxpp::StorageResult<std::optional<ledger::JournalEntryId>> read =
    engine().latestJournalEntryOf(*owner, ledger::AccountType::PlayerPendingWithdrawal, ledger::LedgerOperation::WithdrawalRequested);
  const std::optional<ledger::JournalEntryId>* const revision = boxpp::valueOf(read);
  if (!revision)
  {
    return boxpp::ServiceResult<WithdrawalRevision>::ofError(boxpp::unavailable(storageErrorText(boxpp::errorOf(read))));
  }

  return boxpp::ServiceResult<WithdrawalRevision>::of(ledger::expectValid(WithdrawalRevisionValidator::create({
                                                                            .player_id = player,
                                                                            .revision  = *revision,
                                                                          }),
                                                                          "a withdrawal revision"));
}

boxpp::ServiceResult<JournalEntry> LedgerService::journalEntry(const ledger_api::JournalEntryId& id) noexcept
{
  const std::string named                                          = "journal entry " + id.toString();
  const boxpp::StorageResult<std::optional<JournalEntryData>> read = engine().journalEntry(id);
  const std::optional<JournalEntryData>* const found               = boxpp::valueOf(read);
  if (!found)
  {
    return boxpp::ServiceResult<JournalEntry>::ofError(boxpp::unavailable(storageErrorText(boxpp::errorOf(read))));
  }

  if (!*found)
  {
    return boxpp::ServiceResult<JournalEntry>::ofError(boxpp::notFound("no " + named));
  }

  const JournalEntryData& stored = **found;
  std::map<ledger::AccountId, Account> accounts;
  if (const std::optional<std::string> unavailable = readTransferAccounts(stored, named, accounts))
  {
    return boxpp::ServiceResult<JournalEntry>::ofError(boxpp::unavailable(*unavailable));
  }

  std::vector<PostingLine> postings;
  if (const std::optional<std::string> unavailable = addPostingLines(stored, named, accounts, postings))
  {
    return boxpp::ServiceResult<JournalEntry>::ofError(boxpp::unavailable(*unavailable));
  }

  return boxpp::ServiceResult<JournalEntry>::of(journalEntryAnswer(stored, accounts, postings));
}

std::optional<std::string>
LedgerService::readTransferAccounts(const JournalEntryData& stored, const std::string& named, std::map<ledger::AccountId, Account>& accounts) noexcept
{
  for (const TransferData& transfer : stored.transfers())
  {
    for (const ledger::AccountId& accountId : {transfer.from_account_id(), transfer.to_account_id()})
    {
      if (accounts.find(accountId) != accounts.end())
      {
        continue;
      }

      const boxpp::StorageResult<std::optional<AccountData>> read = storedAccount(accountId);
      const std::optional<AccountData>* const account             = boxpp::valueOf(read);
      if (!account)
      {
        return storageErrorText(boxpp::errorOf(read));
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

std::optional<Account> LedgerService::accountForLegs(const ledger::AccountId& id, std::optional<std::string>& firstReadFailure) noexcept
{
  const boxpp::StorageResult<std::optional<AccountData>> read = storedAccount(id);
  const std::optional<AccountData>* const account             = boxpp::valueOf(read);
  if (!account)
  {
    if (!firstReadFailure)
    {
      firstReadFailure = storageErrorText(boxpp::errorOf(read));
    }

    return std::nullopt;
  }

  return *account ? std::optional<Account>(AccountDataValidator::toAccount(**account)) : std::nullopt;
}
