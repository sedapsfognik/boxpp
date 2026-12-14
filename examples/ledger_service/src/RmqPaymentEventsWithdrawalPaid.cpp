#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsWithdrawalPaid.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/LedgerLifetime.hpp"
#include "src/glue/RmqAnswers.hpp"

// Queue payment_events, message WithdrawalPaid (`event: withdrawal_paid`): the RabbitMQ twin of
// POST /withdrawal/pay. Publishes an EntryPosted to ledger.events.

BOXPP_RMQ(LedgerService, WithdrawalPaid, body)
{
  if (!body)
  {
    return boxpp::RmqResult<EntryPosted>::makeError("an empty WithdrawalPaid");
  }
  return ledger_service::rmqAnswerOf(ledger_service::engine().post(ledger::operations::withdrawal::paid(*body)),
                                     body->transaction_id().value() + ":withdrawal_paid");
}
