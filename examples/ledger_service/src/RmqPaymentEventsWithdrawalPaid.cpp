#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsWithdrawalPaid.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// Queue payment_events, message WithdrawalPaid (`event: withdrawal_paid`): the RabbitMQ twin of
// POST /withdrawal/pay. Publishes an EntryPosted to ledger.events.

BOXPP_RMQ(LedgerService, WithdrawalPaid, body)
{
  return ledger_service::published(
    ledger_service::engine().post(ledger::templates::withdrawal::paid(ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalApproveByPp), *body)),
    body->transaction_id().value() + ":withdrawal_paid");
}
