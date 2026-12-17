#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::withdrawalRequested(const WithdrawalRequested& request) noexcept
{
  return receiptOfPosting(ledger::operations::withdrawal::requested(request));
}
