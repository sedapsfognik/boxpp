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
  const std::optional<ledger::ExternalRefId>& tableId = request.table_id();
  const Account expenseAccount                        = ledger::operations::getHouseRakebackExpenseAccount(moneyConfig, request.player_id());

  const Account toAccount = tableId ? ledger::operations::getPlayerInPlayAccount(request.player_id(), moneyConfig, *tableId)
                                    : ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);

  const std::vector<JournalEntryLink> links =
    tableId ? std::vector<JournalEntryLink>{ledger::operations::getGameSessionLink(*tableId)} : std::vector<JournalEntryLink>{};

  return ledger::operations::getJournalEntrySpec({
    .operation_id      = ledger::LedgerOperation::PokerRakebackPaid,
    .operation_version = ledger::chart::version1(),
    .reason_id         = ledger::UpdateBalanceReason::Rakeback,
    .idempotency_key   = request.idempotency_key(),
    .links             = links,
    .transfers         = {ledger::operations::transfer(expenseAccount, toAccount, request.funds().amount())},
  });
}
