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

/// How boxpp delivers at-least-once calls (docs/proposals/OUTBOX.md), over any OutboxStore: the
/// transactional outbox, dispatched after the commit, with a polling relay. The calls a commit wrote are
/// its own for the settings' lease (OutboxStore::add), so the worker that committed sends them as they are,
/// with no claim (deliver()); each run of the retry job claims what is due in one statement (claimDue()).
/// Calls are sent with no transaction or row lock open (send(): through the sender of the client each call
/// names), and their verdicts recorded in one statement each (recordVerdicts()): Delivered calls are
/// removed; Retry keeps a call for the retry job after a backoff that doubles from the settings'
/// first_backoff up to max_backoff; Refused ends it in a transaction of its own that runs the service's
/// onRefused (recordRefusal()). A call never gives up on its own: past the settings' loud_after attempts,
/// each retry is logged as an error with its attempts and its error. One ordering key's calls go in order:
/// a call written while an older one of its key is pending is left to the retry job, which takes only the
/// oldest pending call of each key, and a key's calls after one that wasn't delivered aren't sent. Outbox
/// runs the phases on connections it borrows (send with none held, then record); deliver() and
/// deliverDue() run them on one store.
class OutboxDelivery
{
public:
  /// What a refusal does, inside the transaction that records it (the service's onRefused, bound to that
  /// transaction): its failure rolls the refusal back, so the call is sent again later.
  using RefusalHook = std::function<std::optional<ServiceError>(const OutboxCallData& call, const Delivery& refusal)>;

  /// A call sent (or not) and what became of it: its verdict, or std::nullopt when it wasn't sent (an
  /// older call of its ordering key in the same batch wasn't delivered).
  struct Attempt
  {
    OutboxCallData call;
    std::optional<Delivery> delivery;
  };

  /// `senders` (one per client the calls name) outlive the delivery.
  OutboxDelivery(OutboxSettings settings, std::vector<const OutboxSender*> senders) noexcept;

  /// Delivers `calls` (a commit's, which it owns; or claimed) on `store`: send(), recordVerdicts(), then
  /// recordRefusal() for each refusal. How many were delivered.
  std::uint32_t deliver(OutboxStore& store, const std::vector<OutboxCallData>& calls, const RefusalHook& onRefused) const noexcept;

  /// One run of the retry job on `store`: claimDue(), then deliver(). How many were delivered, or why the
  /// due calls couldn't be claimed.
  ServiceResult<std::uint32_t> deliverDue(OutboxStore& store, const RefusalHook& onRefused) const noexcept;

  /// The due calls, at most the settings' batch, oldest first, claimed for the settings' lease
  /// (OutboxStore::claimDue): a worker that dies while sending them leaves them to a later run.
  StorageResult<std::vector<OutboxCallData>> claimDue(OutboxStore& store) const noexcept;

  /// Sends `calls` in their order, each through its client's sender, except a call whose
  /// ordering key already had one not delivered in this batch.
  std::vector<Attempt> send(const std::vector<OutboxCallData>& calls) const noexcept;

  /// Records every verdict but refusals: the delivered calls removed, the retried ones due after their
  /// backoff, the ones not sent due again now. What it couldn't record is due when its lease ends, and is
  /// sent again. The refusals, for recordRefusal().
  std::vector<Attempt> recordVerdicts(OutboxStore& store, const std::vector<Attempt>& attempts) const noexcept;

  /// A refusal, in its own transaction on `store`: the call marked refused and `onRefused` run in it.
  /// When either fails both roll back, and the call is due again now (it is sent again).
  void recordRefusal(OutboxStore& store, const Attempt& refusal, const RefusalHook& onRefused) const noexcept;

  /// How many of `attempts` were delivered.
  static std::uint32_t deliveredIn(const std::vector<Attempt>& attempts) noexcept;

  /// How long a call waits after its `attempts`-th failed attempt: first_backoff, doubled for each
  /// attempt before it, at most max_backoff.
  std::chrono::milliseconds backoffAfter(std::uint32_t attempts) const noexcept;

  const OutboxSettings& settings() const noexcept;

private:
  /// The call sent through its client's sender; a client no sender serves is retried (a deployment
  /// without its sender yet), logged as an error.
  Delivery sendOne(const OutboxCallData& call) const noexcept;

  OutboxSettings settings_;
  std::vector<const OutboxSender*> senders_;
};

} // namespace boxpp
