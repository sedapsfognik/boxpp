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

/// boxpp_outbox in memory, for OutboxDelivery's tests: the same rules as PostgresOutboxStore (a call written
/// behind a pending one of its ordering key is held back and due now, any other is its writer's for the
/// lease; the retry job claims what is due and the oldest pending call of its key, skipping a row another
/// worker holds; a delivered call is removed), a clock the test moves, and transactions that roll back to
/// where begin() found the table.
class MemoryOutboxStore final : public OutboxStore
{
public:
  StorageResult<void> begin(std::chrono::milliseconds lockTimeout) noexcept override;
  StorageResult<void> commit() noexcept override;
  void rollback() noexcept override;

  StorageResult<std::vector<Written>> add(const std::vector<NewOutboxCallData>& calls, std::chrono::milliseconds lease) noexcept override;
  StorageResult<std::vector<OutboxCallData>> claimDue(std::uint32_t limit, std::chrono::milliseconds lease) noexcept override;
  StorageResult<void> removeDelivered(const std::vector<std::int64_t>& ids) noexcept override;
  StorageResult<void> markDue(const std::vector<std::int64_t>& ids) noexcept override;
  StorageResult<void> markRefused(std::int64_t id, const std::string& reason) noexcept override;
  StorageResult<void> markRetry(std::int64_t id, const std::string& error, std::chrono::milliseconds after) noexcept override;

  /// Moves the clock forward.
  void advance(std::chrono::milliseconds by) noexcept;
  /// Another worker holds the call (its row lock): claimDue skips it.
  void holdElsewhere(std::int64_t id) noexcept;

  /// The call's status, attempts and last error as stored (std::nullopt: no such call, or delivered and removed).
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
  /// No pending call of its ordering key comes before it.
  bool firstOfItsKey(const OutboxCallData& call) const noexcept;
  /// A pending call of `key` is stored.
  bool pendingOf(const std::string& key) const noexcept;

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
