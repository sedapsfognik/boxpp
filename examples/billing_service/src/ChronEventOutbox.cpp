#include "generated/cpp/service/BillingService/endpoints/ChronEventOutbox.hpp"

#include "BillingService.hpp"

#include <boxpp/service/chron/ChronResult.hpp>

// chron/event_outbox (every 2 s): publishes billing's events on RabbitMQ `events`, 100 a run, oldest
// first (today's ObserverEventProcessor). An event RabbitMQ refuses stays pending and is tried again.

BOXPP_CHRON(BillingService, BillingService& service)
{
  return boxpp::ChronResult::of(service.publishEventOutbox());
}
