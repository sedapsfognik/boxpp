#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::withdrawalWithheld(const WithdrawalWithheld& request) noexcept
{
  return receiptOfPosting(ledger::operations::withdrawal::withheld(request));
}
