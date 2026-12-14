#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsDepositApproved.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/LedgerLifetime.hpp"
#include "src/glue/RmqAnswers.hpp"

// Queue payment_events, message DepositApproved (`event: deposit_approved`): the RabbitMQ twin of
// POST /deposit/approve — the same operation and the same idempotency key, so a deposit that arrives both
// as a webhook and as an event is one entry. Publishes an EntryPosted to ledger.events.

BOXPP_RMQ(LedgerService, DepositApproved, body)
{
  if (!body)
  {
    return boxpp::RmqResult<EntryPosted>::makeError("an empty DepositApproved");
  }
  return ledger_service::rmqAnswerOf(ledger_service::engine().post(ledger::operations::deposit::approved(*body)),
                                     body->transaction_id().value() + ":deposit_approved");
}
