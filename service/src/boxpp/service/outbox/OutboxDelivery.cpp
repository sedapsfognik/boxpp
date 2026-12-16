#include "enums/DeliveryTypeConversions.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/outbox/Deliveries.hpp>
#include <boxpp/service/outbox/OutboxDelivery.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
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

// Why a store call wasn't done, for the log; std::nullopt when it was.
std::optional<std::string> whyNot(const StorageResult<void>& result) noexcept
{
  return result.ok() ? std::nullopt : std::optional<std::string>(errorOf(result).message());
}

} // namespace

OutboxDelivery::OutboxDelivery(OutboxSettings settings, std::vector<const OutboxSender*> senders) noexcept
  : settings_(std::move(settings))
  , senders_(std::move(senders))
{
}

bool OutboxDelivery::deliver(OutboxStore& store, const std::int64_t id, const RefusalHook& onRefused) const noexcept
{
  if (const std::optional<std::string> notBegun = whyNot(store.begin(settings_.lock_timeout())))
  {
    spdlog::warn("[outbox] call {}: {}", id, *notBegun);
    return false;
  }

  const StorageResult<std::optional<OutboxCallData>> locked = store.lockDeliverable(id);
  const std::optional<OutboxCallData>* const lockedCall     = valueOf(locked);
  if (!lockedCall || !*lockedCall)
  {
    // Delivered or refused already, held by another worker, or waiting behind an older call of its key.
    store.rollback();
    if (locked.error)
    {
      spdlog::warn("[outbox] call {}: {}", id, locked.error->message());
    }

    return false;
  }

  const OutboxCallData& call = **lockedCall;
  const Delivery delivery    = send(call);
  if (const std::optional<std::string> unrecorded = record(store, call, delivery, onRefused))
  {
    // Rolled back, refusal hook included: the call stays pending and is sent again.
    store.rollback();
    spdlog::error("[outbox] {}: {} not recorded: {}", callText(call), deliveryText(delivery), *unrecorded);
    return false;
  }

  if (const std::optional<std::string> notCommitted = whyNot(store.commit()))
  {
    spdlog::error("[outbox] {}: {} not recorded: {}", callText(call), deliveryText(delivery), *notCommitted);
    return false;
  }

  return delivery.type() == DeliveryType::Delivered;
}

ServiceResult<std::uint32_t> OutboxDelivery::deliverDue(OutboxStore& store, const RefusalHook& onRefused) const noexcept
{
  const StorageResult<std::vector<std::int64_t>> due = store.dueCalls(settings_.batch());
  const std::vector<std::int64_t>* const ids         = valueOf(due);
  if (!ids)
  {
    return ServiceResult<std::uint32_t>::ofError(asServiceError(errorOf(due)));
  }

  std::uint32_t delivered = 0;
  for (const std::int64_t id : *ids)
  {
    delivered += deliver(store, id, onRefused) ? 1 : 0;
  }

  return ServiceResult<std::uint32_t>::of(delivered);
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

std::optional<std::string>
OutboxDelivery::record(OutboxStore& store, const OutboxCallData& call, const Delivery& delivery, const RefusalHook& onRefused) const noexcept
{
  const std::uint32_t attempts = call.attempts() + 1;
  const std::string reason     = delivery.reason().value_or(toStringStd(delivery.type()));
  if (delivery.type() == DeliveryType::Delivered)
  {
    return whyNot(store.markDelivered(call.id()));
  }

  if (delivery.type() == DeliveryType::Refused)
  {
    spdlog::error("[outbox] {} refused after {} attempt(s): {}", callText(call), attempts, reason);
    if (const std::optional<std::string> notMarked = whyNot(store.markRefused(call.id(), reason)))
    {
      return notMarked;
    }

    const std::optional<ServiceError> hooked = onRefused ? onRefused(call, delivery) : std::nullopt;
    return hooked ? std::optional<std::string>(errorText(*hooked)) : std::nullopt;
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

  return whyNot(store.markRetry(call.id(), reason, wait));
}

} // namespace boxpp
