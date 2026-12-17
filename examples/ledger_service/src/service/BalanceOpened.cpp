#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::balanceOpened(const BalanceOpened& request) noexcept
{
  return receiptOfPosting(ledger::operations::balance::opened(request));
}
