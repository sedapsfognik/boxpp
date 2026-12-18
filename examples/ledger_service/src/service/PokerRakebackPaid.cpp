#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <vector>

Receipt LedgerService::pokerRakebackPaid(const PokerRakebackPaid& request) noexcept
{
  return getReceiptOfPosting(planPokerRakebackPaid(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPokerRakebackPaid(const PokerRakebackPaid& request) noexcept
{
  const MoneyConfig moneyConfig                       = ledger::operations::getMoneyConfig(request.funds());
  const std::optional<ledger::ExternalRefId>& tableId = request.tableId();
  const Account expenseAccount                        = ledger::operations::getHouseRakebackExpenseAccount(moneyConfig, request.playerId());

  const Account toAccount = tableId ? ledger::operations::getPlayerInPlayAccount(request.playerId(), moneyConfig, *tableId)
                                    : ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);

  const std::vector<JournalEntryLink> links =
    tableId ? std::vector<JournalEntryLink>{ledger::operations::getGameSessionLink(*tableId)} : std::vector<JournalEntryLink>{};

  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::PokerRakebackPaid,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = ledger::UpdateBalanceReason::Rakeback,
    .idempotencyKey   = request.idempotencyKey(),
    .links            = links,
    .transfers        = {ledger::operations::transfer(expenseAccount, toAccount, request.funds().amount())},
  });
}
