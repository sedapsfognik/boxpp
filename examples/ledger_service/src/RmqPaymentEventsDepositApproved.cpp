#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsDepositApproved.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/payments.h"

// Queue payment_events, message DepositApproved (`event: deposit_approved`): the RabbitMQ twin of
// POST /deposits — the same template and the same idempotency key, so a deposit that arrives both
// as a webhook and as an event is one entry. Publishes an EntryPosted to ledger.events.

// clang-format off
BOXPP_RMQ(LedgerService, DepositApproved, body)
// clang-format on
{
  ledger::templates::payments::DepositArgs a;
  a.player          = body->player().value();
  a.unit            = ledger_service::unitOf(body->currency());
  a.provider        = body->provider();
  a.amount          = body->amount().value();
  a.transactionUuid = body->transaction().value();
  return ledger_service::published(
    [&] { return ledger_service::engine().post(ledger::templates::payments::depositApprove(ledger_service::meta(ledger_service::reason::Deposit), a)); },
    a.transactionUuid + ":" + a.state);
}
