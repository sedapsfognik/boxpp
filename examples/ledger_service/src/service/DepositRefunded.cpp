#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::depositRefunded(const DepositRefunded& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::refunded(request));
}
