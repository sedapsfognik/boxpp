#include "src/glue/LedgerReads.hpp"

#include "generated/cpp/models/JournalEntryValidator.hpp"
#include "generated/cpp/models/PlayerBalancesValidator.hpp"
#include "generated/cpp/models/PostingLineValidator.hpp"
#include "generated/cpp/models/TransferLineValidator.hpp"
#include "generated/cpp/models/WithdrawalRevisionValidator.hpp"
#include "generated/cpp/models/storage/AccountDataValidator.hpp"
#include "generated/cpp/types/OwnerId.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/ReadResult.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/casino/RollbackLegs.hpp"
#include "src/glue/LedgerLifetime.hpp"
#include "src/glue/RunningLedger.hpp"
#include "src/glue/StorageFailureText.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <spdlog/spdlog.h>

namespace ledger_service
{

namespace
{

// A stored row the API can't show: only a corrupt database (or a bug) makes one. Logged; a read
// answers it as unavailable (a handler can't answer 500).
std::string logCorrupt(const std::string& what) noexcept
{
  spdlog::error("[ledger] {}", what);
  return what;
}

// An account by its row id (the journal names accounts by id), committed data.
ledger::ReadResult<std::optional<AccountData>> storedAccount(const ledger::AccountId& id) noexcept
{
  const RunningLedger* const running = runningLedger();
  return running ? running->storage->account(id)
                 : ledger::ReadResult<std::optional<AccountData>>::fail(ledger::StorageFault::Failed, "the ledger is not started");
}

// The journal entry a casino callback posted, among the journal entries linked to its id: the one
// keyed by the callback (a rollback links its targets too); nullptr when none is.
const JournalEntryData* callbackJournalEntry(const std::vector<JournalEntryData>& linked, const std::string& callbackId) noexcept
{
  const std::string key = "casino:" + callbackId;
  for (const JournalEntryData& journalEntry : linked)
  {
    if (journalEntry.idempotency_key() && journalEntry.idempotency_key()->value() == key)
    {
      return &journalEntry;
    }
  }
  return nullptr;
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

} // namespace

ReadAnswer<PlayerBalances> playerBalances(const ledger_api::PlayerId& player) noexcept
{
  const std::optional<ledger_api::OwnerId> owner = ledger_api::OwnerId::create(player.value()).value;
  if (!owner)
  {
    return ReadAnswer<PlayerBalances>{.unavailable = logCorrupt("player " + std::to_string(player.value()) + " is no OwnerId")};
  }
  const ledger::ReadResult<std::vector<AccountData>> read = engine().balancesOf(ledger::OwnerType::Player, *owner);
  const std::vector<AccountData>* const accounts          = ledger::valueOf(read);
  if (!accounts)
  {
    return ReadAnswer<PlayerBalances>{.unavailable = describe(ledger::failureOf(read))};
  }
  std::vector<AccountBalance> balances;
  balances.reserve(accounts->size());
  for (const AccountData& account : *accounts)
  {
    balances.push_back(AccountDataValidator::toAccountBalance(account));
  }
  return ReadAnswer<PlayerBalances>{.model = ledger::expectValid(PlayerBalancesValidator::create({
                                                                   .player_id = player,
                                                                   .accounts  = balances,
                                                                 }),
                                                                 "a player's balances")};
}

ReadAnswer<WithdrawalRevision> withdrawalRevision(const ledger_api::PlayerId& player) noexcept
{
  const std::optional<ledger_api::OwnerId> owner = ledger_api::OwnerId::create(player.value()).value;
  if (!owner)
  {
    return ReadAnswer<WithdrawalRevision>{.unavailable = logCorrupt("player " + std::to_string(player.value()) + " is no OwnerId")};
  }
  const ledger::ReadResult<std::optional<ledger::JournalEntryId>> read =
    engine().latestJournalEntryOf(*owner, ledger::AccountType::PlayerPendingWithdrawal, ledger::JournalTemplate::WithdrawalRequested);
  const std::optional<ledger::JournalEntryId>* const revision = ledger::valueOf(read);
  if (!revision)
  {
    return ReadAnswer<WithdrawalRevision>{.unavailable = describe(ledger::failureOf(read))};
  }
  return ReadAnswer<WithdrawalRevision>{.model = ledger::expectValid(WithdrawalRevisionValidator::create({
                                                                       .player_id = player,
                                                                       .revision  = *revision,
                                                                     }),
                                                                     "a withdrawal revision")};
}

ReadAnswer<JournalEntry> journalEntry(const ledger_api::JournalEntryId& id) noexcept
{
  const std::string named                                        = "journal entry " + std::to_string(id.value());
  const ledger::ReadResult<std::optional<JournalEntryData>> read = engine().journalEntry(id);
  const std::optional<JournalEntryData>* const found             = ledger::valueOf(read);
  if (!found)
  {
    return ReadAnswer<JournalEntry>{.unavailable = describe(ledger::failureOf(read))};
  }
  if (!*found)
  {
    return ReadAnswer<JournalEntry>{.missing = "no " + named};
  }
  const JournalEntryData& stored = **found;

  // Transfers and postings name accounts by row id; the answer names them by what they are.
  std::map<ledger::AccountId, Account> accounts;
  for (const TransferData& transfer : stored.transfers())
  {
    for (const ledger::AccountId& accountId : {transfer.from_account_id(), transfer.to_account_id()})
    {
      if (accounts.find(accountId) != accounts.end())
      {
        continue;
      }
      const ledger::ReadResult<std::optional<AccountData>> storedRead = storedAccount(accountId);
      const std::optional<AccountData>* const account                 = ledger::valueOf(storedRead);
      if (!account)
      {
        return ReadAnswer<JournalEntry>{.unavailable = describe(ledger::failureOf(storedRead))};
      }
      if (!*account)
      {
        return ReadAnswer<JournalEntry>{.unavailable = logCorrupt(named + " names account " + std::to_string(accountId.value()) + ", which isn't stored")};
      }
      accounts.emplace(accountId, AccountDataValidator::toAccount(**account));
    }
  }
  std::vector<PostingLine> postings;
  for (const PostingData& posting : stored.postings())
  {
    const auto account = accounts.find(posting.account_id());
    if (account == accounts.end())
    {
      return ReadAnswer<JournalEntry>{
        .unavailable = logCorrupt(named + " posts to account " + std::to_string(posting.account_id().value()) + " outside its transfers"),
      };
    }
    postings.push_back(ledger::expectValid(PostingLineValidator::create({
                                             .account       = account->second,
                                             .seq           = posting.seq(),
                                             .amount        = posting.amount(),
                                             .balance_after = posting.balance_after(),
                                           }),
                                           "a stored posting's line"));
  }
  // The stored journal entry is a valid model, so its fields already have the API's types.
  return ReadAnswer<JournalEntry>{.model = ledger::expectValid(JournalEntryValidator::create({
                                                                 .template_id               = stored.template_id(),
                                                                 .template_version          = stored.template_version(),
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
                                                               "a stored journal entry")};
}

CasinoLegs casinoLegsOf(const std::vector<ledger_api::RefId>& callbackIds) noexcept
{
  CasinoLegs found;
  // The first account read that failed inside legsOf, which asks for the accounts it needs.
  std::optional<std::string> firstReadFailure;
  const auto readAccount = [&firstReadFailure](const ledger::AccountId& id) noexcept -> std::optional<Account>
  {
    const ledger::ReadResult<std::optional<AccountData>> read = storedAccount(id);
    const std::optional<AccountData>* const account           = ledger::valueOf(read);
    if (!account)
    {
      if (!firstReadFailure)
      {
        firstReadFailure = describe(ledger::failureOf(read));
      }
      return std::nullopt;
    }
    return *account ? std::optional<Account>(AccountDataValidator::toAccount(**account)) : std::nullopt;
  };
  for (const ledger_api::RefId& callbackId : callbackIds)
  {
    const ledger::ReadResult<std::vector<JournalEntryData>> read = engine().journalEntriesByLink(ledger::templates::aggregatorTxLink(callbackId));
    const std::vector<JournalEntryData>* const linked            = ledger::valueOf(read);
    if (!linked)
    {
      return CasinoLegs{.unavailable = describe(ledger::failureOf(read))};
    }
    const JournalEntryData* const callback = callbackJournalEntry(*linked, callbackId.value());
    if (!callback)
    {
      return CasinoLegs{.missing = callbackId.value()};
    }
    const std::vector<RolledBack> legs = ledger::templates::casino::legsOf(*callback, readAccount);
    if (firstReadFailure)
    {
      return CasinoLegs{.unavailable = firstReadFailure};
    }
    found.legs.insert(found.legs.end(), legs.begin(), legs.end());
    found.entries.push_back(callback->id());
  }
  return found;
}

} // namespace ledger_service
