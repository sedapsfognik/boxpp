#pragma once

#include "enums/OutboxStatus.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <boxpp/service/outbox/OutboxStore.hpp>

namespace boxpp::test
{

/// boxpp_outbox in memory, for OutboxDelivery's tests: the same rules as PostgresOutboxStore (pending,
/// due, the oldest pending call of its ordering key, a row another worker holds is skipped), a clock the
/// test moves, and transactions that roll back to where begin() found the table.
class MemoryOutboxStore final : public OutboxStore
{
public:
  StorageResult<void> begin(std::chrono::milliseconds lockTimeout) noexcept override;
  StorageResult<void> commit() noexcept override;
  void rollback() noexcept override;

  StorageResult<std::int64_t> add(const NewOutboxCallData& call) noexcept override;
  StorageResult<std::vector<std::int64_t>> dueCalls(std::uint32_t limit) noexcept override;
  StorageResult<std::optional<OutboxCallData>> lockDeliverable(std::int64_t id) noexcept override;
  StorageResult<void> markDelivered(std::int64_t id) noexcept override;
  StorageResult<void> markRefused(std::int64_t id, const std::string& reason) noexcept override;
  StorageResult<void> markRetry(std::int64_t id, const std::string& error, std::chrono::milliseconds after) noexcept override;

  /// Moves the clock forward.
  void advance(std::chrono::milliseconds by) noexcept;
  /// Another worker holds the call (its row lock): lockDeliverable skips it.
  void holdElsewhere(std::int64_t id) noexcept;

  /// The call's status, attempts and last error as stored (std::nullopt: no such call).
  std::optional<OutboxStatus> statusOf(std::int64_t id) const noexcept;
  std::uint32_t attemptsOf(std::int64_t id) const noexcept;
  std::optional<std::string> lastErrorOf(std::int64_t id) const noexcept;
  /// When the call is due again, from the clock's start.
  std::chrono::milliseconds dueAt(std::int64_t id) const noexcept;
  /// How many transactions were committed and rolled back.
  std::uint32_t commits() const noexcept;
  std::uint32_t rollbacks() const noexcept;

private:
  /// The call with its attempts and error changed.
  static OutboxCallData changed(const OutboxCallData& call, std::uint32_t attempts, const std::optional<std::string>& error) noexcept;
  bool firstOfItsKey(const OutboxCallData& call) const noexcept;

  std::map<std::int64_t, OutboxCallData> calls_;
  std::map<std::int64_t, OutboxStatus> statuses_;
  std::map<std::int64_t, std::chrono::milliseconds> due_;
  std::map<std::int64_t, OutboxCallData> savedCalls_;
  std::map<std::int64_t, OutboxStatus> savedStatuses_;
  std::map<std::int64_t, std::chrono::milliseconds> savedDue_;
  std::set<std::int64_t> heldElsewhere_;
  std::chrono::milliseconds now_{0};
  std::int64_t nextId_     = 1;
  std::uint32_t commits_   = 0;
  std::uint32_t rollbacks_ = 0;
};

} // namespace boxpp::test
