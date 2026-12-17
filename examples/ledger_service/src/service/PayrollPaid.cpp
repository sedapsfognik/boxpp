#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::payrollPaid(const PayrollPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::payroll::paid(request));
}
