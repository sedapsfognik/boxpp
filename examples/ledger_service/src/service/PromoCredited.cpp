#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <vector>

Receipt LedgerService::promoCredited(const PromoCredited& request) noexcept
{
  return getReceiptOfPosting(planPromoCredited(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPromoCredited(const PromoCredited& request) noexcept
{
  const MoneyConfig moneyConfig                       = ledger::operations::getMoneyConfig(request.funds());
  const std::optional<ledger::ExternalRefId>& tableId = request.table_id();

  const Account toAccount = tableId ? ledger::operations::getPlayerInPlayAccount(request.player_id(), moneyConfig, *tableId)
                                    : ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);

  return ledger::operations::getJournalEntrySpec({
    .operation_id      = ledger::LedgerOperation::PromoCredited,
    .operation_version = ledger::chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = request.idempotency_key(),
    .links             = tableId
                           ? std::vector<JournalEntryLink>{ledger::operations::getCampaignLink(request.campaign_id()), ledger::operations::getGameSessionLink(*tableId)}
                           : std::vector<JournalEntryLink>{ledger::operations::getCampaignLink(request.campaign_id())},
    .transfers         = {ledger::operations::transfer(
      ledger::operations::getHouseBonusExpenseAccount(moneyConfig, request.campaign_id()), toAccount, request.funds().amount())},
  });
}
