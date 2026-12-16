#pragma once

#include "generated/cpp/boxpp/NewOutboxCallData.hpp"
#include "generated/cpp/boxpp/OutboxCallData.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>

namespace boxpp
{

/// boxpp_outbox on one connection (docs/proposals/OUTBOX.md): boxpp::PostgresOutboxStore over a
/// SqlTransaction, a test's in-memory one. Every delivery runs in its own transaction: begin(), lock the
/// call, record the verdict, commit(). Like every storage, each call answers a boxpp::StorageResult.
class OutboxStore
{
public:
  virtual ~OutboxStore() noexcept = default;

  virtual StorageResult<void> begin(std::chrono::milliseconds lockTimeout) noexcept = 0;
  virtual StorageResult<void> commit() noexcept                                     = 0;
  virtual void rollback() noexcept                                                  = 0;

  /// Writes a pending call, due now; its id.
  virtual StorageResult<std::int64_t> add(const NewOutboxCallData& call) noexcept = 0;

  /// Up to `limit` ids of pending calls that are due and are each the oldest pending call of their
  /// ordering key, oldest first: what the retry job delivers.
  virtual StorageResult<std::vector<std::int64_t>> dueCalls(std::uint32_t limit) noexcept = 0;

  /// The call `id`, locked until the transaction ends, when it can be delivered now: it is pending, no
  /// other worker holds it (FOR UPDATE SKIP LOCKED) and no older call of its ordering key is pending.
  /// std::nullopt otherwise.
  virtual StorageResult<std::optional<OutboxCallData>> lockDeliverable(std::int64_t id) noexcept = 0;

  /// Delivered: one more attempt, done.
  virtual StorageResult<void> markDelivered(std::int64_t id) noexcept = 0;

  /// Refused: one more attempt, never sent again.
  virtual StorageResult<void> markRefused(std::int64_t id, const std::string& reason) noexcept = 0;

  /// To retry: one more attempt, its error, due again `after` from now.
  virtual StorageResult<void> markRetry(std::int64_t id, const std::string& error, std::chrono::milliseconds after) noexcept = 0;
};

} // namespace boxpp
