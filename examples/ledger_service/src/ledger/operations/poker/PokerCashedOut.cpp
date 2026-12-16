#include "ledger/core/JsonText.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/poker/DrainAndClose.hpp"
#include "ledger/operations/poker/PokerOperations.hpp"

#include <optional>

namespace ledger::operations::poker
{

namespace
{

// Leaves the table: all chips back to available; closes player_in_play(table).
Result<JournalEntrySpec> cashedOutAll(const PokerCashedOut& request) noexcept
{
  const Account inPlayAccount    = playerInPlayAccount(request.player_id(), request.money_config(), request.table_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), request.money_config());
  return drainAndClose(LedgerOperation::PokerCashedOut,
                       request.reason_id(),
                       request.idempotency_key(),
                       {gameSessionLink(request.table_id())},
                       inPlayAccount,
                       availableAccount,
                       "table");
}

// Takes `funds` chips off the table to available; closes player_in_play(table) when that empties it.
Result<JournalEntrySpec> cashedOutPart(const PokerCashedOut& request, const Funds& funds) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(funds);
  const PositiveCents chips      = funds.amount();
  const Account inPlayAccount    = playerInPlayAccount(request.player_id(), moneyConfig, request.table_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::PokerCashedOut,
      .operation_version = chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {gameSessionLink(request.table_id())},
      .transfers         = {transfer(inPlayAccount, availableAccount, chips)},
      .reads             = {inPlayAccount},
      .planner_input     = "close-if-empty",
    },
    // The planner sees the balance before this journal entry: taking all of it closes the table.
    [inPlayAccount, chips](const BalanceView& balances) noexcept
    {
      return balances.balance(inPlayAccount) == chips ? planned({}, {inPlayAccount}) : planned({});
    });
}

} // namespace

Result<JournalEntrySpec> cashedOut(const PokerCashedOut& request) noexcept
{
  const std::optional<Funds>& funds = request.funds();
  if (!funds)
  {
    return cashedOutAll(request);
  }

  if (moneyConfigOf(*funds) != request.money_config())
  {
    return Result<JournalEntrySpec>::fail("every amount of the request must be in the same money type and currency (" + jsonText(request.money_config()) + ")");
  }

  return cashedOutPart(request, *funds);
}

} // namespace ledger::operations::poker
