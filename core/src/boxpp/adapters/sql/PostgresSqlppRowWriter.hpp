#pragma once

#include <cstdint>

#include <boxpp/adapters/sql/SqlppRowWriterBase.hpp>

#include <string_view>

namespace boxpp
{

// Writes a model into a PostgreSQL table (sqlpp11) as one INSERT or UPDATE.
//
// Usage (insert):
//   boxpp::PostgresSqlppRowWriter writer(*conn, table);
//   writer.skip({ "id", "created_at" });
//   auto result = CreateXxxRequestValidator::write(model, writer);
//   if (result.error) { /* handle */ }
//   auto insertedId = *result.id;
//
// Usage (update):
//   boxpp::PostgresSqlppRowWriter writer(*conn, table, rowId);   // UPDATE ... WHERE id = rowId
//
// PostgreSQL specifics:
// - The inserted row id comes from the INSERT itself: when the table has an
//   integer `id` column the statement is `INSERT ... RETURNING id`, which
//   returns the id the row was stored with — generated (SERIAL, BIGSERIAL,
//   IDENTITY, any sequence default) or written explicitly. One round trip, and
//   safe under concurrency: the id belongs to this statement's row. Without an
//   integer `id` column commit() returns 0.
// - Booleans are written as TRUE/FALSE by the sqlpp11 connector.
class PostgresSqlppRowWriter final : public detail::SqlppRowWriterBase
{
public:
  /// Collects fields only; commit() does nothing until an executor is set.
  PostgresSqlppRowWriter() noexcept = default;

  /// Update mode without a connection (see setExecutor()).
  explicit PostgresSqlppRowWriter(uint64_t id) noexcept;

  /// Insert into `table` on `conn` (a sqlpp::postgresql::connection).
  template<typename Connection, typename Table>
  PostgresSqlppRowWriter(Connection& conn, const Table& table) noexcept;

  /// Update the row `updateId` of `table` on `conn`.
  template<typename Connection, typename Table>
  PostgresSqlppRowWriter(Connection& conn, const Table& table, uint64_t updateId) noexcept;

  std::string_view getMimeType() const noexcept override;

private:
  /// commit(): the INSERT or the UPDATE, the database's exception turned into the error.
  template<typename Connection, typename Table>
  static CommitResult write(const SqlppRowWriterBase& writer, Connection& conn) noexcept;

  /// The INSERT, and the id the row was stored with. sqlpp11 throws on a database error.
  template<typename Connection, typename Table>
  static CommitResult insert(const SqlppRowWriterBase& writer, Connection& conn);
};

} // namespace boxpp

#include "PostgresSqlppRowWriter.tpp"
