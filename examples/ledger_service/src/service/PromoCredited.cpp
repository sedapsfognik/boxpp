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
  const std::optional<ledger::ExternalRefId>& tableId = request.tableId();

  const Account toAccount = tableId ? ledger::operations::getPlayerInPlayAccount(request.playerId(), moneyConfig, *tableId)
                                    : ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);

  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::PromoCredited,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = request.reasonId(),
    .idempotencyKey   = request.idempotencyKey(),
    .links            = tableId
                          ? std::vector<JournalEntryLink>{ledger::operations::getCampaignLink(request.campaignId()), ledger::operations::getGameSessionLink(*tableId)}
                          : std::vector<JournalEntryLink>{ledger::operations::getCampaignLink(request.campaignId())},
    .transfers        = {ledger::operations::transfer(
      ledger::operations::getHouseBonusExpenseAccount(moneyConfig, request.campaignId()), toAccount, request.funds().amount())},
  });
}
