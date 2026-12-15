#include "BillingService.hpp"
#include "billing/ledger/LedgerOutbox.hpp"
#include "billing/psps/payplace/PayplacePreauth.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/RefusedHold.hpp"
#include "generated/cpp/enums/OutboxStatus.hpp"
#include "generated/cpp/models/storage/EventOutboxData.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <spdlog/spdlog.h>

// The chron jobs: the two outboxes (the ledger's postings, billing's events) and Payplace's card holds.
// A failure is the job's error (logged); the job stays scheduled either way.

boxpp::Outcome<void> BillingService::deliverLedgerOutbox() noexcept
{
  // A handler posts its own rows right after it commits; this is for the ones the ledger didn't answer
  // then, 100 rows a run.
  const BillingSettings& settings = serviceSettings();
  const boxpp::Outcome<std::uint32_t> delivered =
    billing::ledger::deliverPending(storage_,
                                    ledger_,
                                    100,
                                    [&settings](billing::BillingTx& tx, const LedgerPostingData& posting, const PostingAnswer& answer)
                                    {
                                      return billing::withdrawals::closeRefusedHold(tx, settings, posting, answer);
                                    });
  if (!delivered.value)
  {
    return boxpp::Outcome<void>::fail(delivered.failure.value_or(boxpp::internal("the ledger outbox wasn't read")));
  }
  if (*delivered.value > 0)
  {
    spdlog::info("[billing] ledger outbox: {} posting(s) delivered", *delivered.value);
  }
  return boxpp::Outcome<void>::of();
}

boxpp::Outcome<void> BillingService::publishEventOutbox() noexcept
{
  // Billing's events on RabbitMQ `events`, 100 a run, oldest first (today's ObserverEventProcessor). An
  // event RabbitMQ refuses stays pending and is tried again.
  const std::string exchange                    = serviceSettings().events_exchange();
  boxpp::RmqClient& events                      = eventsRmq();
  const boxpp::Outcome<std::uint32_t> published = storage_.write<std::uint32_t>(
    [&events, &exchange](billing::BillingTx& tx) -> boxpp::Outcome<std::uint32_t>
    {
      const boxpp::Outcome<std::vector<EventOutboxData>> pending = tx.pendingEvents(100);
      if (!pending.ok())
      {
        return boxpp::Outcome<std::uint32_t>::fail(*pending.failure);
      }
      std::uint32_t count = 0;
      for (const EventOutboxData& event : *pending.value)
      {
        const bool sent                            = events.publish(exchange, std::string(event.routing_key().value()), std::string(event.payload().value()));
        const std::optional<boxpp::Failure> marked = tx.markEvent(event.id(),
                                                                  sent ? billing_api::OutboxStatus::Posted : billing_api::OutboxStatus::Pending,
                                                                  sent ? std::nullopt : std::optional<std::string>("RabbitMQ refused it"));
        if (marked)
        {
          return boxpp::Outcome<std::uint32_t>::fail(*marked);
        }
        count += sent ? 1 : 0;
      }
      return boxpp::Outcome<std::uint32_t>::of(count);
    });
  if (!published.value)
  {
    return boxpp::Outcome<void>::fail(published.failure.value_or(boxpp::internal("the event outbox wasn't read")));
  }
  return boxpp::Outcome<void>::of();
}

boxpp::Outcome<void> BillingService::payplacePreauth() noexcept
{
  const std::optional<boxpp::Failure> failed = billing::psps::payplace::runPreauth(*this);
  return failed ? boxpp::Outcome<void>::fail(*failed) : boxpp::Outcome<void>::of();
}
