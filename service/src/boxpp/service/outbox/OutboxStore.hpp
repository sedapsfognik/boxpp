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
/// SqlTransaction, a test's in-memory one. The transactional outbox with dispatch after the commit: add()
/// writes a transaction's calls inside it, in one statement, and the transaction owns them for a lease; right after the commit that
/// transaction's worker sends it and records the verdict, each one statement outside a transaction
/// (removeDelivered(), markRetry(), markDue()). The retry job (a polling relay) takes what is due with
/// claimDue(). Only a refusal is a transaction: begin(), markRefused(), the service's onRefused, commit().
/// Like every storage, each call answers a boxpp::StorageResult.
class OutboxStore
{
public:
  /// A call add() wrote, and whether an older pending call of its ordering key holds it back (then it is
  /// the retry job's, due now; otherwise its writer's, due after the lease).
  struct Written
  {
    OutboxCallData call;
    bool held;
  };

  virtual ~OutboxStore() noexcept = default;

  virtual StorageResult<void> begin(std::chrono::milliseconds lockTimeout) noexcept = 0;
  virtual StorageResult<void> commit() noexcept                                     = 0;
  virtual void rollback() noexcept                                                  = 0;

  /// Writes a transaction's pending calls, in their order, in one statement (just before its COMMIT). Each is its
  /// writer's for `lease` (due then, so the retry job leaves it alone), unless an older pending call of its
  /// ordering key, written by another transaction, holds it back: then due now, and the retry job sends it in its
  /// key's order. The transaction's own calls never hold each other back. The calls, in the order given.
  virtual StorageResult<std::vector<Written>> add(const std::vector<NewOutboxCallData>& calls, std::chrono::milliseconds lease) noexcept = 0;

  /// The retry job's claim, one statement: up to `limit` pending calls that are due and are each the oldest
  /// pending call of their ordering key, oldest first, not held by another worker (FOR UPDATE SKIP LOCKED),
  /// due again after `lease`, so no other worker sends them meanwhile and a worker that dies mid-send leaves
  /// them for later. By id.
  virtual StorageResult<std::vector<OutboxCallData>> claimDue(std::uint32_t limit, std::chrono::milliseconds lease) noexcept = 0;

  /// Delivered: the calls are done, and removed.
  virtual StorageResult<void> removeDelivered(const std::vector<std::int64_t>& ids) noexcept = 0;

  /// Not sent (an older call of their key wasn't delivered): due again now, no attempt counted.
  virtual StorageResult<void> markDue(const std::vector<std::int64_t>& ids) noexcept = 0;

  /// Refused: one more attempt, never sent again.
  virtual StorageResult<void> markRefused(std::int64_t id, const std::string& reason) noexcept = 0;

  /// To retry: one more attempt, its error, due again `after` from now.
  virtual StorageResult<void> markRetry(std::int64_t id, const std::string& error, std::chrono::milliseconds after) noexcept = 0;
};

} // namespace boxpp
