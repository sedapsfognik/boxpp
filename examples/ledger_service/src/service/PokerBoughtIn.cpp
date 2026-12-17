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
  return receiptOfPosting(planPokerBoughtIn(request));
}

namespace ledger::operations::poker
{

namespace
{

// A buy-in, rebuy or auto-rebuy: available → player_in_play(table).
Result<JournalEntrySpec> boughtInFromAvailable(const PokerBoughtIn& request) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account inPlayAccount    = playerInPlayAccount(request.player_id(), moneyConfig, request.table_id());
  return journalEntrySpec({
    .operation_id      = LedgerOperation::PokerBoughtIn,
    .operation_version = chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = request.idempotency_key(),
    .links             = {gameSessionLink(request.table_id())},
    .transfers         = {transfer(availableAccount, inPlayAccount, request.funds().amount())},
  });
}

// Seats a waitlisted player with `funds` chips (the table-rejoin rule may make it differ from what
// the entry holds): the entry pays it, what the entry holds above it goes back to available, what it
// lacks comes from available. Closes the entry.
Result<JournalEntrySpec> boughtInFromWaitlist(const PokerBoughtIn& request, const ExternalRefId& waitlistEntryId) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account waitlistAccount  = playerInWaitlistAccount(request.player_id(), moneyConfig, waitlistEntryId);
  const Account inPlayAccount    = playerInPlayAccount(request.player_id(), moneyConfig, request.table_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const PositiveCents chips      = request.funds().amount();
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::PokerBoughtIn,
      .operation_version = chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {gameSessionLink(request.table_id())},
      .reads             = {waitlistAccount, inPlayAccount, availableAccount},
      .planner_input     = chips.toString(),
      .close_after       = {waitlistAccount},
    },
    [chips, waitlistAccount, inPlayAccount, availableAccount](const BalanceView& balances) noexcept
    {
      if (balances.status(waitlistAccount) != AccountStatus::Open)
      {
        return rejected("waitlist entry: already closed");
      }

      const Cents held = balances.balance(waitlistAccount);

      const Cents used = std::min(held, asCents(chips));
      return moves({transferIfAny(waitlistAccount, inPlayAccount, used),
                    transferIfAny(waitlistAccount, availableAccount, asCents(held - used)),
                    transferIfAny(availableAccount, inPlayAccount, asCents(chips - used))});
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
