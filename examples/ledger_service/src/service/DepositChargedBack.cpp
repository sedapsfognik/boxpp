#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::depositChargedBack(const DepositChargedBack& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::chargedBack(request));
}
