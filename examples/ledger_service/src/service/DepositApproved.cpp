#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::depositApproved(const DepositApproved& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::approved(request));
}
