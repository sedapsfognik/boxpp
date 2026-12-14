#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

#include <optional>
#include <vector>

namespace ledger::templates::poker
{

Result<JournalEntrySpec> rakebackPaid(const PokerRakebackPaid& request) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<ExternalRefId>& tableId = request.table_id();
  const Account expenseAccount                = houseRakebackExpenseAccount(moneyConfig);
  const Account toAccount =
    tableId ? playerInPlayAccount(request.player_id(), moneyConfig, *tableId) : playerAvailableAccount(request.player_id(), moneyConfig);
  const std::vector<JournalEntryLink> links = tableId ? std::vector<JournalEntryLink>{gameSessionLink(*tableId)} : std::vector<JournalEntryLink>{};
  return journalEntrySpec({
    .template_id      = JournalTemplate::PokerRakebackPaid,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::Rakeback,
    .idempotency_key  = request.idempotency_key(),
    .links            = links,
    .transfers        = {transfer(expenseAccount, toAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::poker
