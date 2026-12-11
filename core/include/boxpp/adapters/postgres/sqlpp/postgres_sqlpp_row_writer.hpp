#pragma once

#include <cstdint>

#include <boxpp/adapters/detail/sqlpp_row_writer_base.hpp>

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
  PostgresSqlppRowWriter() = default;

  /// Update mode without a connection (see setExecutor()).
  explicit PostgresSqlppRowWriter(uint64_t id) noexcept : SqlppRowWriterBase(id)
  {
  }

  /// Insert into `table` on `conn` (a sqlpp::postgresql::connection).
  template<typename Connection, typename Table>
  PostgresSqlppRowWriter(Connection& conn, const Table& table) noexcept;

  /// Update the row `updateId` of `table` on `conn`.
  template<typename Connection, typename Table>
  PostgresSqlppRowWriter(Connection& conn, const Table& table, uint64_t updateId) noexcept;

  PostgresSqlppRowWriter(PostgresSqlppRowWriter&&)            = default;
  PostgresSqlppRowWriter& operator=(PostgresSqlppRowWriter&&) = default;
  ~PostgresSqlppRowWriter() noexcept override                 = default;

  std::string_view getMimeType() const noexcept override
  {
    return "application/x-postgres-row";
  }
};

} // namespace boxpp

// The writer's database side needs the sqlpp11 PostgreSQL connector (its INSERT
// supports RETURNING), which in turn needs the libpq headers.
#if __has_include(<sqlpp11/insert.h>) && __has_include(<sqlpp11/postgresql/postgresql.h>) && __has_include(<libpq-fe.h>)

#include <sqlpp11/postgresql/postgresql.h>

namespace boxpp
{
namespace detail
{

// Alias for the id column in INSERT ... RETURNING (result member boxppInsertedId).
SQLPP_ALIAS_PROVIDER(boxppInsertedId)

struct PostgresInsertPolicy
{
  // PostgreSQL's own INSERT: unlike the generic one it supports RETURNING.
  template<typename Connection, typename Table>
  static auto makeInsert(Connection& conn, const Table& table)
  {
    return sqlpp::postgresql::dynamic_insert_into(conn, table).dynamic_set();
  }

  template<typename Table, typename Connection, typename Stmt>
  static int64_t insert(Connection& conn, Stmt& stmt, const SqlppRowWriterBase& /*writer*/)
  {
    // PostgreSQL answers a plain INSERT with the affected row count only, so the
    // id is asked for in the same statement.
    if constexpr (IdColumn<Table>::integral)
    {
      // RETURNING <table>.id AS boxpp_inserted_id: the fixed alias gives the
      // result row a member name that does not depend on the table definition.
      using Id  = typename IdColumn<Table>::Column;
      auto rows = conn(stmt.returning(Id{}.as(boxppInsertedId)));
      if (rows.empty())
      {
        return 0;
      }
      return static_cast<int64_t>(rows.front().boxppInsertedId.value()); // safe: sqlpp11 result, empty() checked above
    }
    else
    {
      conn(stmt);
      return 0;
    }
  }
};

} // namespace detail

template<typename Connection, typename Table>
PostgresSqlppRowWriter::PostgresSqlppRowWriter(Connection& conn, const Table& /*table*/) noexcept
{
  setExecutor(
    [&conn](const SqlppRowWriterBase& w) noexcept -> CommitResult
    {
      return detail::executeSqlppWrite<Connection, Table, detail::PostgresInsertPolicy>(w, conn);
    });
}

template<typename Connection, typename Table>
PostgresSqlppRowWriter::PostgresSqlppRowWriter(Connection& conn, const Table& /*table*/, uint64_t updateId) noexcept : SqlppRowWriterBase(updateId)
{
  setExecutor(
    [&conn](const SqlppRowWriterBase& w) noexcept -> CommitResult
    {
      return detail::executeSqlppWrite<Connection, Table, detail::PostgresInsertPolicy>(w, conn);
    });
}

} // namespace boxpp

#endif // sqlpp11 + PostgreSQL connector available
