#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsWithdrawalPaid.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/payments.h"

// Queue payment_events, message WithdrawalPaid (`event: withdrawal_paid`): the RabbitMQ twin of
// POST /withdrawals/paid. Publishes an EntryPosted to ledger.events.

// clang-format off
BOXPP_RMQ(LedgerService, WithdrawalPaid, body)
// clang-format on
{
  const ledger::templates::payments::WithdrawalArgs withdrawal{ .player          = body->player().value(),
                                                                .unit            = ledger_service::unitOf(body->currency()),
                                                                .provider        = ledger_service::providerRef(body->provider()),
                                                                .amount          = body->amount().value(),
                                                                .transactionUuid = body->transaction().value(),
                                                                .feeToHouse      = body->fee_to_house().value_or(0) };
  return ledger_service::published(ledger_service::engine().post(ledger::templates::payments::withdrawalPaid(
                                     ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalApproveByPp), withdrawal)),
                                   withdrawal.transactionUuid + ":withdrawal_paid");
}
