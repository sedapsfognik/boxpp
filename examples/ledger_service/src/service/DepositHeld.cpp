#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::depositHeld(const DepositHeld& request) noexcept
{
  return receiptOfPosting(ledger::operations::deposit::held(request));
}
