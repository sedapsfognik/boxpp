#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::fundsConfiscated(const FundsConfiscated& request) noexcept
{
  return receiptOfPosting(ledger::operations::funds::confiscated(request));
}
