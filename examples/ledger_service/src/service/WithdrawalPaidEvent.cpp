#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

// The RabbitMQ payment event is the twin of POST /deposit/approve and /withdrawal/pay: the same operation
// and the same idempotency key (transaction + state), so a payment that arrives both as a webhook and as
// an event is one journal entry.

boxpp::ServiceResult<EntryPosted> LedgerService::withdrawalPaidEvent(const WithdrawalPaid& event) noexcept
{
  return entryPostedOf(engine().post(ledger::operations::withdrawal::paid(event)), event.transaction_id().value() + ":withdrawal_paid");
}
