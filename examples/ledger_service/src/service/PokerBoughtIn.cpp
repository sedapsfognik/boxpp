#include "logic/core/AsCents.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/poker/DrainAndClose.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

#include <algorithm>
#include <optional>
#include <string>

Receipt LedgerService::pokerBoughtIn(const PokerBoughtIn& request) noexcept
{
  return getReceiptOfPosting(planPokerBoughtIn(request));
}

namespace ledger::operations::poker
{

namespace
{

// A buy-in, rebuy or auto-rebuy: available → player_in_play(table).
Result<JournalEntrySpec> boughtInFromAvailable(const PokerBoughtIn& request) noexcept
{
  const MoneyConfig moneyConfig        = getMoneyConfig(request.funds());
  const Account playerAvailableAccount = getPlayerAvailableAccount(request.playerId(), moneyConfig);
  const Account playerInPlayAccount    = getPlayerInPlayAccount(request.playerId(), moneyConfig, request.tableId());
  return getJournalEntrySpec({
    .operationId      = LedgerOperation::PokerBoughtIn,
    .operationVersion = chart::version1(),
    .reasonId         = request.reasonId(),
    .idempotencyKey   = request.idempotencyKey(),
    .links            = {getGameSessionLink(request.tableId())},
    .transfers        = {transfer(playerAvailableAccount, playerInPlayAccount, request.funds().amount())},
  });
}

// Seats a waitlisted player with `funds` chips (the table-rejoin rule may make it differ from what
// the entry holds): the entry pays it, what the entry holds above it goes back to available, what it
// lacks comes from available. Closes the entry.
Result<JournalEntrySpec> boughtInFromWaitlist(const PokerBoughtIn& request, const ExternalRefId& waitlistEntryId) noexcept
{
  const MoneyConfig moneyConfig         = getMoneyConfig(request.funds());
  const Account playerInWaitlistAccount = getPlayerInWaitlistAccount(request.playerId(), moneyConfig, waitlistEntryId);
  const Account playerInPlayAccount     = getPlayerInPlayAccount(request.playerId(), moneyConfig, request.tableId());
  const Account playerAvailableAccount  = getPlayerAvailableAccount(request.playerId(), moneyConfig);
  const PositiveCents amount            = request.funds().amount();
  return getJournalEntrySpec(
    {
      .operationId      = LedgerOperation::PokerBoughtIn,
      .operationVersion = chart::version1(),
      .reasonId         = request.reasonId(),
      .idempotencyKey   = request.idempotencyKey(),
      .links            = {getGameSessionLink(request.tableId())},
      .reads            = {playerInWaitlistAccount, playerInPlayAccount, playerAvailableAccount},
      .plannerInput     = amount.toString(),
      .closeAfter       = {playerInWaitlistAccount},
    },
    [amount, playerInWaitlistAccount, playerInPlayAccount, playerAvailableAccount](const BalanceView& balances) noexcept
    {
      if (balances.getStatus(playerInWaitlistAccount) != AccountStatus::Open)
      {
        return rejected("waitlist entry: already closed");
      }

      const Cents balance = balances.getBalance(playerInWaitlistAccount);

      const Cents used = std::min(balance, asCents(amount));
      return moves({transferIfAny(playerInWaitlistAccount, playerInPlayAccount, used),
                    transferIfAny(playerInWaitlistAccount, playerAvailableAccount, asCents(balance - used)),
                    transferIfAny(playerAvailableAccount, playerInPlayAccount, asCents(amount - used))});
    });
}

} // namespace

} // namespace ledger::operations::poker

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPokerBoughtIn(const PokerBoughtIn& request) noexcept
{
  const std::optional<ledger::ExternalRefId>& waitlistEntryId = request.waitlistEntryId();
  return waitlistEntryId ? ledger::operations::poker::boughtInFromWaitlist(request, *waitlistEntryId)
                         : ledger::operations::poker::boughtInFromAvailable(request);
}
