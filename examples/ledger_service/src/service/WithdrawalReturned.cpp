#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::withdrawalReturned(const WithdrawalReturned& request) noexcept
{
  return receiptOfPosting(ledger::operations::withdrawal::returned(request));
}
