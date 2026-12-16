#include "enums/DeliveryKindConversions.hpp"

#include <algorithm>
#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/outbox/Deliveries.hpp>
#include <boxpp/service/outbox/OutboxDelivery.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

std::string callText(const OutboxCallData& call) noexcept
{
  const std::string key = call.ordering_key() ? " [" + *call.ordering_key() + "]" : "";
  return "call " + std::to_string(call.id()) + " (" + call.client() + " " + call.endpoint() + key + ")";
}

} // namespace

OutboxDelivery::OutboxDelivery(OutboxSettings settings, std::vector<const OutboxSender*> senders) noexcept
  : settings_(std::move(settings))
  , senders_(std::move(senders))
{
}

bool OutboxDelivery::deliver(OutboxStore& store, const std::int64_t id, const RefusalHook& onRefused) const noexcept
{
  if (const std::optional<Failure> begun = store.begin(settings_.lock_timeout()))
  {
    spdlog::warn("[outbox] call {}: {}", id, failureText(*begun));
    return false;
  }

  const Outcome<std::optional<OutboxCallData>> locked = store.lockDeliverable(id);
  if (!locked.ok() || !locked.value || !*locked.value)
  {
    // Delivered or refused already, held by another worker, or waiting behind an older call of its key.
    store.rollback();
    if (locked.failure)
    {
      spdlog::warn("[outbox] call {}: {}", id, failureText(*locked.failure));
    }

    return false;
  }

  const OutboxCallData& call = **locked.value;
  const Delivery delivery    = send(call);
  if (const std::optional<Failure> unrecorded = record(store, call, delivery, onRefused))
  {
    // Rolled back, refusal hook included: the call stays pending and is sent again.
    store.rollback();
    spdlog::error("[outbox] {}: {} not recorded: {}", callText(call), deliveryText(delivery), failureText(*unrecorded));
    return false;
  }

  if (const std::optional<Failure> committed = store.commit())
  {
    spdlog::error("[outbox] {}: {} not recorded: {}", callText(call), deliveryText(delivery), failureText(*committed));
    return false;
  }

  return delivery.kind() == DeliveryKind::Delivered;
}

Outcome<std::uint32_t> OutboxDelivery::deliverDue(OutboxStore& store, const RefusalHook& onRefused) const noexcept
{
  const Outcome<std::vector<std::int64_t>> due = store.dueCalls(settings_.batch());
  if (!due.ok() || !due.value)
  {
    return Outcome<std::uint32_t>::fail(due.failure.value_or(internal("boxpp_outbox: the due calls weren't read")));
  }

  std::uint32_t delivered = 0;
  for (const std::int64_t id : *due.value)
  {
    delivered += deliver(store, id, onRefused) ? 1 : 0;
  }

  return Outcome<std::uint32_t>::of(delivered);
}

std::chrono::milliseconds OutboxDelivery::backoffAfter(const std::uint32_t attempts) const noexcept
{
  const std::chrono::milliseconds longest = settings_.max_backoff();
  std::chrono::milliseconds wait          = settings_.first_backoff();
  for (std::uint32_t attempt = 1; attempt < attempts && wait < longest; ++attempt)
  {
    wait *= 2;
  }

  return std::min(wait, longest);
}

const OutboxSettings& OutboxDelivery::settings() const noexcept
{
  return settings_;
}

Delivery OutboxDelivery::send(const OutboxCallData& call) const noexcept
{
  for (const OutboxSender* const sender : senders_)
  {
    if (sender && sender->client() == call.client())
    {
      return sender->send(call);
    }
  }

  spdlog::error("[outbox] {}: no sender for the client {}: the service doesn't deliver its calls", callText(call), call.client());
  return retry("no sender for the client " + call.client());
}

std::optional<Failure>
OutboxDelivery::record(OutboxStore& store, const OutboxCallData& call, const Delivery& delivery, const RefusalHook& onRefused) const noexcept
{
  const std::uint32_t attempts = call.attempts() + 1;
  const std::string reason     = delivery.reason().value_or(toStringStd(delivery.kind()));
  if (delivery.kind() == DeliveryKind::Delivered)
  {
    return store.markDelivered(call.id());
  }

  if (delivery.kind() == DeliveryKind::Refused)
  {
    spdlog::error("[outbox] {} refused after {} attempt(s): {}", callText(call), attempts, reason);
    if (const std::optional<Failure> marked = store.markRefused(call.id(), reason))
    {
      return marked;
    }

    return onRefused ? onRefused(call, delivery) : std::nullopt;
  }

  const std::chrono::milliseconds wait = backoffAfter(attempts);
  if (attempts >= settings_.loud_after())
  {
    spdlog::error("[outbox] {} still not delivered after {} attempts, retried in {} ms: {}", callText(call), attempts, wait.count(), reason);
  }
  else
  {
    spdlog::warn("[outbox] {} not delivered (attempt {}), retried in {} ms: {}", callText(call), attempts, wait.count(), reason);
  }

  return store.markRetry(call.id(), reason, wait);
}

} // namespace boxpp
