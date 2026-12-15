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

  std::optional<Failure> begin(std::chrono::milliseconds lockTimeout) noexcept override;
  std::optional<Failure> commit() noexcept override;
  void rollback() noexcept override;

  Outcome<std::int64_t> add(const NewOutboxCallData& call) noexcept override;
  Outcome<std::vector<std::int64_t>> dueCalls(std::uint32_t limit) noexcept override;
  Outcome<std::optional<OutboxCallData>> lockDeliverable(std::int64_t id) noexcept override;
  std::optional<Failure> markDelivered(std::int64_t id) noexcept override;
  std::optional<Failure> markRefused(std::int64_t id, const std::string& reason) noexcept override;
  std::optional<Failure> markRetry(std::int64_t id, const std::string& error, std::chrono::milliseconds after) noexcept override;

private:
  /// One row of a result: each column's text, std::nullopt for SQL NULL.
  using Row = std::vector<std::optional<std::string>>;

  /// One statement, its `parameters` bound ($1, $2, …; std::nullopt is NULL): its rows, or its failure
  /// named as SqlTransaction names one (Unavailable for a broken connection or a dead transaction).
  Outcome<std::vector<Row>> query(const std::string& statement, const std::vector<std::optional<std::string>>& parameters) noexcept;

  SqlTransaction& sql_;
};

} // namespace boxpp
