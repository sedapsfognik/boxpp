#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::withdrawalPaid(const WithdrawalPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::withdrawal::paid(request));
}
