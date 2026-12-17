#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::compensationPaid(const CompensationPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::compensation::paid(request));
}
