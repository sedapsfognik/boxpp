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
  const Account playerInPlayAccount    = getPlayerInPlayAccount(request.playerId(), request.moneyConfig(), request.tableId());
  const Account playerAvailableAccount = getPlayerAvailableAccount(request.playerId(), request.moneyConfig());
  return drainAndClose(LedgerOperation::PokerCashedOut,
                       request.reasonId(),
                       request.idempotencyKey(),
                       {getGameSessionLink(request.tableId())},
                       playerInPlayAccount,
                       playerAvailableAccount,
                       "table");
}

// Takes `funds` chips off the table to available; closes player_in_play(table) when that empties it.
Result<JournalEntrySpec> cashedOutPart(const PokerCashedOut& request, const Funds& funds) noexcept
{
  const MoneyConfig moneyConfig        = getMoneyConfig(funds);
  const PositiveCents amount           = funds.amount();
  const Account playerInPlayAccount    = getPlayerInPlayAccount(request.playerId(), moneyConfig, request.tableId());
  const Account playerAvailableAccount = getPlayerAvailableAccount(request.playerId(), moneyConfig);
  return getJournalEntrySpec(
    {
      .operationId      = LedgerOperation::PokerCashedOut,
      .operationVersion = chart::version1(),
      .reasonId         = request.reasonId(),
      .idempotencyKey   = request.idempotencyKey(),
      .links            = {getGameSessionLink(request.tableId())},
      .transfers        = {transfer(playerInPlayAccount, playerAvailableAccount, amount)},
      .reads            = {playerInPlayAccount},
      .plannerInput     = "close-if-empty",
    },
    // The planner sees the balance before this journal entry: taking all of it closes the table.
    [playerInPlayAccount, amount](const BalanceView& balances) noexcept
    {
      return balances.getBalance(playerInPlayAccount) == amount ? planned({}, {playerInPlayAccount}) : planned({});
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

  if (ledger::operations::getMoneyConfig(*funds) != request.moneyConfig())
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("every amount of the request must be in the same money type and currency (" +
                                                          request.moneyConfig().toJson() + ")");
  }

  return ledger::operations::poker::cashedOutPart(request, *funds);
}
