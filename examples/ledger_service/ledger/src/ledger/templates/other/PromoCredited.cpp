#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

#include <optional>
#include <vector>

namespace ledger::templates::promo
{

Result<JournalEntrySpec> credited(const PromoCredited& request) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<ExternalRefId>& tableId = request.table_id();
  const Account toAccount =
    tableId ? playerInPlayAccount(request.player_id(), moneyConfig, *tableId) : playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec({
    .template_id      = JournalTemplate::PromoCredited,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .links            = tableId ? std::vector<JournalEntryLink>{campaignLink(request.campaign_id()), gameSessionLink(*tableId)}
                                : std::vector<JournalEntryLink>{campaignLink(request.campaign_id())},
    .transfers        = {transfer(houseBonusExpenseAccount(moneyConfig, request.campaign_id()), toAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::promo
