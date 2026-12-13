#include "ledger/templates/Chart.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

#include <vector>

namespace ledger::templates::poker
{

Result<JournalEntrySpec> rakebackPaid(const PokerRakebackPaid& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const auto& tableId           = request.table_id();
  const Account expenseAccount  = houseRakebackExpenseAccount(moneyConfig);
  const Account toAccount =
    tableId ? playerInPlayAccount(request.player_id(), moneyConfig, *tableId) : playerAvailableAccount(request.player_id(), moneyConfig);
  const std::vector<JournalEntryLink> links = tableId ? std::vector<JournalEntryLink>{gameSessionLink(*tableId)} : std::vector<JournalEntryLink>{};
  return spec({
    .template_id      = JournalTemplate::PokerRakebackPaid,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::Rakeback,
    .idempotency_key  = request.idempotency_key(),
    .links            = links,
    .transfers        = {transfer(expenseAccount, toAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::poker
