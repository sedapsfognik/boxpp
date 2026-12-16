#pragma once

#include "generated/cpp/boxpp/Delivery.hpp"
#include "generated/cpp/boxpp/OutboxCallData.hpp"
#include "generated/cpp/boxpp/ServiceError.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/outbox/OutboxSender.hpp>
#include <boxpp/service/outbox/OutboxStore.hpp>
#include <settings/OutboxSettings.hpp>

namespace boxpp
{

/// How boxpp delivers at-least-once calls (docs/proposals/OUTBOX.md), over any OutboxStore: the first
/// delivery right after the commit and the retry job's runs both deliver one call at a time, each in its
/// own transaction. A call goes through the sender of the client it names; Delivered and Refused end it,
/// Retry keeps it for the retry job after a backoff that doubles from the settings' first_backoff up to
/// max_backoff. A call never gives up on its own: past the settings' loud_after attempts, each retry is
/// logged as an error with its attempts and its error. One ordering key's calls go in order: a call
/// waits while an older one of its key is pending.
class OutboxDelivery
{
public:
  /// What a refusal does, inside the transaction that records it (the service's onRefused, bound to that
  /// transaction): its failure rolls the refusal back, so the call is sent again later.
  using RefusalHook = std::function<std::optional<ServiceError>(const OutboxCallData& call, const Delivery& refusal)>;

  /// `senders` (one per client the calls name) outlive the delivery.
  OutboxDelivery(OutboxSettings settings, std::vector<const OutboxSender*> senders) noexcept;

  /// Delivers the call `id` now when it can be (OutboxStore::lockDeliverable), in its own transaction on
  /// `store`, and records the verdict; a refusal runs `onRefused` in that transaction. Whether the call
  /// was delivered.
  bool deliver(OutboxStore& store, std::int64_t id, const RefusalHook& onRefused) const noexcept;

  /// One run of the retry job: the due calls (OutboxStore::dueCalls), at most the settings' batch, oldest
  /// first, each delivered as deliver() does. How many were delivered, or why the due calls couldn't be
  /// read.
  ServiceResult<std::uint32_t> deliverDue(OutboxStore& store, const RefusalHook& onRefused) const noexcept;

  /// How long a call waits after its `attempts`-th failed attempt: first_backoff, doubled for each
  /// attempt before it, at most max_backoff.
  std::chrono::milliseconds backoffAfter(std::uint32_t attempts) const noexcept;

  const OutboxSettings& settings() const noexcept;

private:
  /// The call sent through its client's sender; a client no sender serves is retried (a deployment
  /// without its sender yet), logged as an error.
  Delivery send(const OutboxCallData& call) const noexcept;

  /// The verdict recorded on the locked call (`onRefused` too for a refusal): why it couldn't be, for the
  /// log (the store's failure, or the refusal hook's).
  std::optional<std::string> record(OutboxStore& store, const OutboxCallData& call, const Delivery& delivery, const RefusalHook& onRefused) const noexcept;

  OutboxSettings settings_;
  std::vector<const OutboxSender*> senders_;
};

} // namespace boxpp
