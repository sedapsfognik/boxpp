#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsWithdrawalPaid.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// Queue payment_events, message WithdrawalPaid (`event: withdrawal_paid`): the RabbitMQ twin of
// POST /withdrawal/pay. Publishes an EntryPosted to ledger.events.

BOXPP_RMQ(LedgerService, WithdrawalPaid, body)
{
  const ledger::templates::withdrawal::Args withdrawal{
    .player          = body->player_id().value(),
    .funds           = ledger_service::fundsOf(*body->funds()),
    .provider        = ledger_service::providerRef(body->provider()),
    .transactionUuid = body->transaction_id().value(),
    .providerTxId    = ledger_service::textOf(body->provider_tx_id()),
    .feeToHouse      = ledger_service::fundsOf(body->fee_to_house()),
  };
  return ledger_service::published(ledger_service::engine().post(ledger::templates::withdrawal::paid(
                                     ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalApproveByPp), withdrawal)),
                                   withdrawal.transactionUuid + ":withdrawal_paid");
}
