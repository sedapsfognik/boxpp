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
  const Account playerAvailableAccount = getPlayerAvailableAccount(request.player_id(), moneyConfig);
  const Account playerInPlayAccount    = getPlayerInPlayAccount(request.player_id(), moneyConfig, request.table_id());
  return getJournalEntrySpec({
    .operation_id      = LedgerOperation::PokerBoughtIn,
    .operation_version = chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = request.idempotency_key(),
    .links             = {getGameSessionLink(request.table_id())},
    .transfers         = {transfer(playerAvailableAccount, playerInPlayAccount, request.funds().amount())},
  });
}

// Seats a waitlisted player with `funds` chips (the table-rejoin rule may make it differ from what
// the entry holds): the entry pays it, what the entry holds above it goes back to available, what it
// lacks comes from available. Closes the entry.
Result<JournalEntrySpec> boughtInFromWaitlist(const PokerBoughtIn& request, const ExternalRefId& waitlistEntryId) noexcept
{
  const MoneyConfig moneyConfig         = getMoneyConfig(request.funds());
  const Account playerInWaitlistAccount = getPlayerInWaitlistAccount(request.player_id(), moneyConfig, waitlistEntryId);
  const Account playerInPlayAccount     = getPlayerInPlayAccount(request.player_id(), moneyConfig, request.table_id());
  const Account playerAvailableAccount  = getPlayerAvailableAccount(request.player_id(), moneyConfig);
  const PositiveCents chips             = request.funds().amount();
  return getJournalEntrySpec(
    {
      .operation_id      = LedgerOperation::PokerBoughtIn,
      .operation_version = chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {getGameSessionLink(request.table_id())},
      .reads             = {playerInWaitlistAccount, playerInPlayAccount, playerAvailableAccount},
      .planner_input     = chips.toString(),
      .close_after       = {playerInWaitlistAccount},
    },
    [chips, playerInWaitlistAccount, playerInPlayAccount, playerAvailableAccount](const BalanceView& balances) noexcept
    {
      if (balances.getStatus(playerInWaitlistAccount) != AccountStatus::Open)
      {
        return rejected("waitlist entry: already closed");
      }

      const Cents balance = balances.getBalance(playerInWaitlistAccount);

      const Cents used = std::min(balance, asCents(chips));
      return moves({transferIfAny(playerInWaitlistAccount, playerInPlayAccount, used),
                    transferIfAny(playerInWaitlistAccount, playerAvailableAccount, asCents(balance - used)),
                    transferIfAny(playerAvailableAccount, playerInPlayAccount, asCents(chips - used))});
    });
}

} // namespace

} // namespace ledger::operations::poker

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPokerBoughtIn(const PokerBoughtIn& request) noexcept
{
  const std::optional<ledger::ExternalRefId>& waitlistEntryId = request.waitlist_entry_id();
  return waitlistEntryId ? ledger::operations::poker::boughtInFromWaitlist(request, *waitlistEntryId)
                         : ledger::operations::poker::boughtInFromAvailable(request);
}
