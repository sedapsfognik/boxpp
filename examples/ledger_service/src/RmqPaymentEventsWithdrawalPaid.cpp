#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsWithdrawalPaid.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// Queue payment_events, message WithdrawalPaid (`event: withdrawal_paid`): the RabbitMQ twin of
// POST /withdrawals/paid. Publishes an EntryPosted to ledger.events.

BOXPP_RMQ(LedgerService, WithdrawalPaid, body)
{
  const ledger::templates::payments::WithdrawalArgs withdrawal{
    .player          = body->player().value(),
    .funds           = ledger_service::fundsOf(*body->funds()),
    .provider        = ledger_service::providerRef(body->provider()),
    .transactionUuid = body->transaction().value(),
    .feeToHouse      = ledger_service::fundsOf(body->fee_to_house()),
  };
  return ledger_service::published(ledger_service::engine().post(ledger::templates::payments::withdrawalPaid(
                                     ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalApproveByPp), withdrawal)),
                                   withdrawal.transactionUuid + ":withdrawal_paid");
}
