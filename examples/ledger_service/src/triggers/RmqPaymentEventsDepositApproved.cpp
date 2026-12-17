#include "generated/cpp/service/LedgerService/endpoints/RmqPaymentEventsDepositApproved.hpp"

#include "service/LedgerService.hpp"

// Queue payment_events, message DepositApproved (`event: deposit_approved`): the RabbitMQ twin of
// POST /deposit/approve — the same operation and the same idempotency key, so a deposit that arrives both
// as a webhook and as an event is one entry. Publishes an EntryPosted to ledger.events; Unavailable
// requeues the message, a refusal nacks it.

BOXPP_RMQ(LedgerService, LedgerService& service, DepositApproved body)
{
  return body ? Result::of(service.depositApprovedEvent(*body)) : Result::makeError("an empty DepositApproved");
}
