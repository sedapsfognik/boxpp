#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/outbox/OutboxStore.hpp>

namespace boxpp
{

class SqlTransaction;

/// boxpp_outbox in PostgreSQL, on the connection a SqlTransaction borrowed (the table
/// `tools/boxpp db new … --outbox` creates; its columns are the same in every service). Its statements
/// are libpq's, with their values as parameters: the table is boxpp's, not the service's sqlpp11
/// tables'.
class PostgresOutboxStore final : public OutboxStore
{
public:
  /// On `sql`'s connection; begin() and commit() are its own (a commit delivers the calls written in
  /// the transaction, SqlTransaction::commit).
  explicit PostgresOutboxStore(SqlTransaction& sql) noexcept;

  StorageResult<void> begin(std::chrono::milliseconds lockTimeout) noexcept override;
  StorageResult<void> commit() noexcept override;
  void rollback() noexcept override;

  StorageResult<std::vector<Written>> add(const std::vector<NewOutboxCallData>& calls, std::chrono::milliseconds lease) noexcept override;
  StorageResult<std::vector<OutboxCallData>> claimDue(std::uint32_t limit, std::chrono::milliseconds lease) noexcept override;
  StorageResult<void> removeDelivered(const std::vector<std::int64_t>& ids) noexcept override;
  StorageResult<void> markDue(const std::vector<std::int64_t>& ids) noexcept override;
  StorageResult<void> markRefused(std::int64_t id, const std::string& reason) noexcept override;
  StorageResult<void> markRetry(std::int64_t id, const std::string& error, std::chrono::milliseconds after) noexcept override;

private:
  /// One row of a result: each column's text, std::nullopt for SQL NULL.
  using Row = std::vector<std::optional<std::string>>;

  /// One statement, its `parameters` bound ($1, $2, …; std::nullopt is NULL): its rows, or its failure
  /// as guardedPostgres names one, by its SQLSTATE: a broken connection or a lock timeout Unavailable, a
  /// deadlock or a serialization failure Retryable, a unique violation Duplicate, any other Rejected.
  StorageResult<std::vector<Row>> query(const std::string& statement, const std::vector<std::optional<std::string>>& parameters) noexcept;
  /// The same for a statement whose rows aren't read (an UPDATE, a DELETE).
  StorageResult<void> execute(const std::string& statement, const std::vector<std::optional<std::string>>& parameters) noexcept;

  SqlTransaction& sql_;
};

} // namespace boxpp
