#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::depositReleased(const DepositReleased& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::released(request));
}
