#include "ledger/core/Plans.hpp"
#include "ledger/core/StableText.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/poker/DrainAndClose.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

#include <optional>

namespace ledger::templates::poker
{

namespace
{

// Leaves the table: all chips back to available; closes player_in_play(table).
Result<JournalEntrySpec> cashedOutAll(const PokerCashedOut& request) noexcept
{
  const Account inPlayAccount    = playerInPlayAccount(request.player_id(), request.money_config(), request.table_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), request.money_config());
  return drainAndClose(JournalTemplate::PokerCashedOut,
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
      .template_id      = JournalTemplate::PokerCashedOut,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {gameSessionLink(request.table_id())},
      .transfers        = {transfer(inPlayAccount, availableAccount, chips)},
      .reads            = {inPlayAccount},
      .planner_input    = "close-if-empty",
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
    return Result<JournalEntrySpec>::fail("every amount of the request must be in the same money type and currency (" + stableText(request.money_config()) +
                                          ")");
  }
  return cashedOutPart(request, *funds);
}

} // namespace ledger::templates::poker
