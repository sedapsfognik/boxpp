#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

#include <optional>
#include <vector>

namespace ledger::operations::promo
{

Result<JournalEntrySpec> credited(const PromoCredited& request) noexcept
{
  const MoneyConfig moneyConfig               = moneyConfigOf(request.funds());
  const std::optional<ExternalRefId>& tableId = request.table_id();
  const Account toAccount =
    tableId ? playerInPlayAccount(request.player_id(), moneyConfig, *tableId) : playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec({
    .operation_id      = LedgerOperation::PromoCredited,
    .operation_version = chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = request.idempotency_key(),
    .links             = tableId ? std::vector<JournalEntryLink>{campaignLink(request.campaign_id()), gameSessionLink(*tableId)}
                                 : std::vector<JournalEntryLink>{campaignLink(request.campaign_id())},
    .transfers         = {transfer(houseBonusExpenseAccount(moneyConfig, request.campaign_id()), toAccount, request.funds().amount())},
  });
}

} // namespace ledger::operations::promo
