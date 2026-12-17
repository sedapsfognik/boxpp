#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::debtWrittenOff(const DebtWrittenOff& request) noexcept
{
  return receiptOfPosting(ledger::operations::debt::writtenOff(request));
}
