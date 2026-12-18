#include "enums/DeliveryTypeConversions.hpp"

#include <algorithm>
#include <optional>
#include <set>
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
  const std::string key = call.orderingKey() ? " [" + *call.orderingKey() + "]" : "";
  return "call " + std::to_string(call.id()) + " (" + call.client() + " " + call.endpoint() + key + ")";
}

// Why a store call wasn't done, for the log; std::nullopt when it was.
std::optional<std::string> whyNot(const StorageResult<void>& result) noexcept
{
  return result.ok() ? std::nullopt : std::optional<std::string>(errorOf(result).message());
}

// Inside the refusal's transaction: the call marked refused, then the service's onRefused; why the first
// that failed did, for the log.
std::optional<std::string> refuse(
  OutboxStore& store, const OutboxCallData& call, const Delivery& delivery, const std::string& reason, const OutboxDelivery::RefusalHook& onRefused) noexcept
{
  if (const std::optional<std::string> notMarked = whyNot(store.markRefused(call.id(), reason)))
  {
    return notMarked;
  }

  const std::optional<ServiceError> hooked = onRefused ? onRefused(call, delivery) : std::nullopt;
  return hooked ? std::optional<std::string>(errorText(*hooked)) : std::nullopt;
}

} // namespace

OutboxDelivery::OutboxDelivery(OutboxSettings settings, std::vector<const OutboxSender*> senders) noexcept
  : settings_(std::move(settings))
  , senders_(std::move(senders))
{
}

std::uint32_t OutboxDelivery::deliver(OutboxStore& store, const std::vector<OutboxCallData>& calls, const RefusalHook& onRefused) const noexcept
{
  const std::vector<Attempt> attempts = send(calls);
  for (const Attempt& refusal : recordVerdicts(store, attempts))
  {
    recordRefusal(store, refusal, onRefused);
  }

  return deliveredIn(attempts);
}

ServiceResult<std::uint32_t> OutboxDelivery::deliverDue(OutboxStore& store, const RefusalHook& onRefused) const noexcept
{
  const StorageResult<std::vector<OutboxCallData>> claimed = claimDue(store);
  const std::vector<OutboxCallData>* const calls           = valueOf(claimed);
  if (!calls)
  {
    return ServiceResult<std::uint32_t>::ofError(asServiceError(errorOf(claimed)));
  }

  return ServiceResult<std::uint32_t>::of(deliver(store, *calls, onRefused));
}

StorageResult<std::vector<OutboxCallData>> OutboxDelivery::claimDue(OutboxStore& store) const noexcept
{
  return store.claimDue(settings_.batch(), settings_.lease());
}

std::vector<OutboxDelivery::Attempt> OutboxDelivery::send(const std::vector<OutboxCallData>& calls) const noexcept
{
  std::vector<Attempt> attempts;
  std::set<std::string> stoppedKeys;
  for (const OutboxCallData& call : calls)
  {
    if (call.orderingKey() && stoppedKeys.count(*call.orderingKey()) != 0)
    {
      attempts.push_back(Attempt{.call = call, .delivery = std::nullopt});
      continue;
    }

    const Delivery delivery = sendOne(call);
    if (delivery.type() != DeliveryType::Delivered && call.orderingKey())
    {
      stoppedKeys.insert(*call.orderingKey());
    }

    attempts.push_back(Attempt{.call = call, .delivery = delivery});
  }

  return attempts;
}

std::vector<OutboxDelivery::Attempt> OutboxDelivery::recordVerdicts(OutboxStore& store, const std::vector<Attempt>& attempts) const noexcept
{
  std::vector<std::int64_t> delivered;
  std::vector<std::int64_t> notSent;
  std::vector<Attempt> refusals;
  for (const Attempt& attempt : attempts)
  {
    if (!attempt.delivery)
    {
      notSent.push_back(attempt.call.id());
      continue;
    }

    const Delivery& delivery = *attempt.delivery;
    if (delivery.type() == DeliveryType::Delivered)
    {
      delivered.push_back(attempt.call.id());
      continue;
    }

    if (delivery.type() == DeliveryType::Refused)
    {
      refusals.push_back(attempt);
      continue;
    }

    const std::uint32_t tries            = attempt.call.attempts() + 1;
    const std::string reason             = delivery.reason().value_or(toStringStd(delivery.type()));
    const std::chrono::milliseconds wait = backoffAfter(tries);
    if (tries >= settings_.loudAfter())
    {
      spdlog::error("[outbox] {} still not delivered after {} attempts, retried in {} ms: {}", callText(attempt.call), tries, wait.count(), reason);
    }
    else
    {
      spdlog::warn("[outbox] {} not delivered (attempt {}), retried in {} ms: {}", callText(attempt.call), tries, wait.count(), reason);
    }

    if (const std::optional<std::string> notMarked = whyNot(store.markRetry(attempt.call.id(), reason, wait)))
    {
      spdlog::error("[outbox] {}: the retry wasn't recorded (sent again after its lease): {}", callText(attempt.call), *notMarked);
    }
  }

  if (const std::optional<std::string> notRemoved = whyNot(store.removeDelivered(delivered)))
  {
    spdlog::error("[outbox] {} delivered call(s) not recorded (sent again after their lease): {}", delivered.size(), *notRemoved);
  }

  if (const std::optional<std::string> notDue = whyNot(store.markDue(notSent)))
  {
    spdlog::warn("[outbox] {} call(s) behind an undelivered one not released (due after their lease): {}", notSent.size(), *notDue);
  }

  return refusals;
}

void OutboxDelivery::recordRefusal(OutboxStore& store, const Attempt& refusal, const RefusalHook& onRefused) const noexcept
{
  const OutboxCallData& call = refusal.call;
  const Delivery delivery    = refusal.delivery.value_or(retry("not sent"));
  const std::string reason   = delivery.reason().value_or(toStringStd(delivery.type()));
  spdlog::error("[outbox] {} refused after {} attempt(s): {}", callText(call), call.attempts() + 1, reason);
  if (const std::optional<std::string> notBegun = whyNot(store.begin(settings_.lockTimeout())))
  {
    spdlog::error("[outbox] {}: the refusal wasn't recorded: {}", callText(call), *notBegun);
    store.markDue({call.id()});
    return;
  }

  if (const std::optional<std::string> failed = refuse(store, call, delivery, reason, onRefused))
  {
    // Rolled back, refusal hook included: the call stays pending and is sent again.
    store.rollback();
    spdlog::error("[outbox] {}: the refusal wasn't recorded: {}", callText(call), *failed);
    store.markDue({call.id()});
    return;
  }

  if (const std::optional<std::string> notCommitted = whyNot(store.commit()))
  {
    spdlog::error("[outbox] {}: the refusal wasn't recorded: {}", callText(call), *notCommitted);
    store.markDue({call.id()});
  }
}

std::uint32_t OutboxDelivery::deliveredIn(const std::vector<Attempt>& attempts) noexcept
{
  std::uint32_t delivered = 0;
  for (const Attempt& attempt : attempts)
  {
    delivered += attempt.delivery && attempt.delivery->type() == DeliveryType::Delivered ? 1 : 0;
  }

  return delivered;
}

std::chrono::milliseconds OutboxDelivery::backoffAfter(const std::uint32_t attempts) const noexcept
{
  const std::chrono::milliseconds maxBackoff = settings_.maxBackoff();
  std::chrono::milliseconds firstBackoff     = settings_.firstBackoff();
  for (std::uint32_t attempt = 1; attempt < attempts && firstBackoff < maxBackoff; ++attempt)
  {
    firstBackoff *= 2;
  }

  return std::min(firstBackoff, maxBackoff);
}

const OutboxSettings& OutboxDelivery::settings() const noexcept
{
  return settings_;
}

Delivery OutboxDelivery::sendOne(const OutboxCallData& call) const noexcept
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

} // namespace boxpp
