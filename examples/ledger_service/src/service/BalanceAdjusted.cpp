#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::balanceAdjusted(const BalanceAdjusted& request) noexcept
{
  return receiptOfPosting(ledger::operations::balance::adjusted(request));
}
