#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsWithdrawalPaid.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/payments.h"

// Queue payment_events, message WithdrawalPaid (`event: withdrawal_paid`): the RabbitMQ twin of
// POST /withdrawals/paid. Publishes an EntryPosted to ledger.events.

// clang-format off
BOXPP_RMQ(LedgerService, WithdrawalPaid, body)
// clang-format on
{
  ledger::templates::payments::WithdrawalArgs a;
  a.player          = body->player().value();
  a.unit            = ledger_service::unitOf(body->currency());
  a.provider        = body->provider();
  a.amount          = body->amount().value();
  a.transactionUuid = body->transaction().value();
  a.feeToHouse      = body->fee_to_house().value_or(0);
  return ledger_service::published(
    [&] { return ledger_service::engine().post(ledger::templates::payments::withdrawalPaid(ledger_service::meta(ledger_service::reason::Withdrawal), a)); },
    a.transactionUuid + ":withdrawal_paid");
}
