#include "logic/core/AsResult.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::balanceOpened(const BalanceOpened& request) noexcept
{
  return getReceiptOfPosting(planBalanceOpened(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planBalanceOpened(const BalanceOpened& request) noexcept
{
  return ledger::operations::balance::opened(
    ledger::operations::getPlayerAvailableAccount(request.player_id(), ledger::operations::getMoneyConfig(request.funds())),
    request.funds().amount(),
    request.reason_id(),
    request.idempotency_key());
}
