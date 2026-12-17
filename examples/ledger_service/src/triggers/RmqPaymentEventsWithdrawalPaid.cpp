#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsWithdrawalPaid.hpp"

#include "service/LedgerService.hpp"

// Queue payment_events, message WithdrawalPaid (`event: withdrawal_paid`): the RabbitMQ twin of
// POST /withdrawal/pay. Publishes an EntryPosted to ledger.events; Unavailable requeues the message,
// a refusal nacks it.

BOXPP_RMQ(LedgerService, LedgerService& service, WithdrawalPaid body)
{
  return body ? Result::of(service.withdrawalPaidEvent(*body)) : Result::makeError("an empty WithdrawalPaid");
}
