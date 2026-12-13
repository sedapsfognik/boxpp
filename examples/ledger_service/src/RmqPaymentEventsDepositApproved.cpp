#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsDepositApproved.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// Queue payment_events, message DepositApproved (`event: deposit_approved`): the RabbitMQ twin of
// POST /deposit/approve — the same template and the same idempotency key, so a deposit that arrives both
// as a webhook and as an event is one entry. Publishes an EntryPosted to ledger.events.

BOXPP_RMQ(LedgerService, DepositApproved, body)
{
  const ledger::templates::deposit::Args deposit{
    .player          = body->player_id().value(),
    .funds           = ledger_service::fundsOf(*body->funds()),
    .provider        = ledger_service::providerRef(body->provider()),
    .transactionUuid = body->transaction_id().value(),
    .providerTxId    = ledger_service::textOf(body->provider_tx_id()),
  };
  return ledger_service::published(
    ledger_service::engine().post(ledger::templates::deposit::approved(ledger_service::meta(ledger_api::UpdateBalanceReason::DepositApproveByPp), deposit)),
    deposit.transactionUuid + ":" + deposit.state);
}
