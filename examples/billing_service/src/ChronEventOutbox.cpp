#include "generated/cpp/service/BillingService/endpoints/ChronEventOutbox.hpp"

#include "billing/storage/Outboxes.hpp"
#include "src/glue/BillingLifetime.hpp"

#include <string>
#include <vector>

#include <boxpp/service/chron/ChronResult.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <spdlog/spdlog.h>

// chron/event_outbox (every 2 s): publishes billing's events on RabbitMQ `events`, 100 a run, oldest
// first (today's ObserverEventProcessor). An event RabbitMQ refuses stays pending and is tried again.

BOXPP_CHRON(BillingService)
{
  billing::Billing& billing                 = billing_service::app();
  const std::string exchange                = billing.settings().events_exchange();
  BillingService* const service             = this;
  const billing::Outcome<std::uint32_t> run = billing.storage().write<std::uint32_t>(
    [service, &exchange](billing::BillingTx& tx) -> billing::Outcome<std::uint32_t>
    {
      const billing::Outcome<std::vector<EventOutboxData>> pending = billing::storage::pendingEvents(tx, 100);
      if (!pending.ok())
      {
        return billing::Outcome<std::uint32_t>::fail(*pending.failure);
      }
      std::uint32_t published = 0;
      for (const EventOutboxData& event : *pending.value)
      {
        const bool sent = service->eventsRmq().publish(exchange, std::string(event.routing_key().value()), std::string(event.payload().value()));
        const std::optional<BillingFailure> marked = billing::storage::markEvent(tx,
                                                                                 event.id(),
                                                                                 sent ? billing_api::OutboxStatus::Posted : billing_api::OutboxStatus::Pending,
                                                                                 sent ? std::nullopt : std::optional<std::string>("RabbitMQ refused it"));
        if (marked)
        {
          return billing::Outcome<std::uint32_t>::fail(*marked);
        }
        published += sent ? 1 : 0;
      }
      return billing::Outcome<std::uint32_t>::of(published);
    });
  if (!run.ok())
  {
    return boxpp::ChronResult::error(run.failure->description());
  }
  return boxpp::ChronResult::ok();
}
