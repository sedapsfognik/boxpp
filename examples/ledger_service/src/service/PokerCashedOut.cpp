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

#include <optional>

Receipt LedgerService::pokerCashedOut(const PokerCashedOut& request) noexcept
{
  return getReceiptOfPosting(planPokerCashedOut(request));
}

namespace ledger::operations::poker
{

namespace
{

// Leaves the table: all chips back to available; closes player_in_play(table).
Result<JournalEntrySpec> cashedOutAll(const PokerCashedOut& request) noexcept
{
  const Account playerInPlayAccount    = getPlayerInPlayAccount(request.player_id(), request.money_config(), request.table_id());
  const Account playerAvailableAccount = getPlayerAvailableAccount(request.player_id(), request.money_config());
  return drainAndClose(LedgerOperation::PokerCashedOut,
                       request.reason_id(),
                       request.idempotency_key(),
                       {getGameSessionLink(request.table_id())},
                       playerInPlayAccount,
                       playerAvailableAccount,
                       "table");
}

// Takes `funds` chips off the table to available; closes player_in_play(table) when that empties it.
Result<JournalEntrySpec> cashedOutPart(const PokerCashedOut& request, const Funds& funds) noexcept
{
  const MoneyConfig moneyConfig        = getMoneyConfig(funds);
  const PositiveCents chips            = funds.amount();
  const Account playerInPlayAccount    = getPlayerInPlayAccount(request.player_id(), moneyConfig, request.table_id());
  const Account playerAvailableAccount = getPlayerAvailableAccount(request.player_id(), moneyConfig);
  return getJournalEntrySpec(
    {
      .operation_id      = LedgerOperation::PokerCashedOut,
      .operation_version = chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {getGameSessionLink(request.table_id())},
      .transfers         = {transfer(playerInPlayAccount, playerAvailableAccount, chips)},
      .reads             = {playerInPlayAccount},
      .planner_input     = "close-if-empty",
    },
    // The planner sees the balance before this journal entry: taking all of it closes the table.
    [playerInPlayAccount, chips](const BalanceView& balances) noexcept
    {
      return balances.getBalance(playerInPlayAccount) == chips ? planned({}, {playerInPlayAccount}) : planned({});
    });
}

} // namespace

} // namespace ledger::operations::poker

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPokerCashedOut(const PokerCashedOut& request) noexcept
{
  const std::optional<Funds>& funds = request.funds();
  if (!funds)
  {
    return ledger::operations::poker::cashedOutAll(request);
  }

  if (ledger::operations::getMoneyConfig(*funds) != request.money_config())
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("every amount of the request must be in the same money type and currency (" +
                                                          request.money_config().toJson() + ")");
  }

  return ledger::operations::poker::cashedOutPart(request, *funds);
}
