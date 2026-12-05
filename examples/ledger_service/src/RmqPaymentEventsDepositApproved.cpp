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
  const ledger::templates::payments::DepositArgs deposit{ .player          = body->player().value(),
                                                          .unit            = ledger_service::unitOf(body->currency()),
                                                          .provider        = ledger_service::providerRef(body->provider()),
                                                          .amount          = body->amount().value(),
                                                          .transactionUuid = body->transaction().value() };
  return ledger_service::published(ledger_service::engine().post(ledger::templates::payments::depositApprove(
                                     ledger_service::meta(ledger_api::UpdateBalanceReason::DepositApproveByPp), deposit)),
                                   deposit.transactionUuid + ":" + deposit.state);
}
