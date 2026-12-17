#pragma once

// The writer's database side needs the sqlpp11 PostgreSQL connector (its INSERT
// supports RETURNING), which in turn needs the libpq headers.
#if __has_include(<sqlpp11/insert.h>) && __has_include(<sqlpp11/postgresql/postgresql.h>) && __has_include(<libpq-fe.h>)

#include <boxpp/adapters/sql/detail/SqlppWrite.hpp>
#include <sqlpp11/postgresql/postgresql.h>

namespace boxpp
{

namespace detail
{
// The alias of the id column in INSERT ... RETURNING (the result row's member boxppInsertedId).
SQLPP_ALIAS_PROVIDER(boxppInsertedId)
} // namespace detail

template<typename Connection, typename Table>
PostgresSqlppRowWriter::PostgresSqlppRowWriter(Connection& conn, const Table& /*table*/) noexcept
{
  setExecutor(
    [&conn](const SqlppRowWriterBase& writer) noexcept
    {
      return write<Connection, Table>(writer, conn);
    });
}

template<typename Connection, typename Table>
PostgresSqlppRowWriter::PostgresSqlppRowWriter(Connection& conn, const Table& /*table*/, const uint64_t updateId) noexcept : SqlppRowWriterBase(updateId)
{
  setExecutor(
    [&conn](const SqlppRowWriterBase& writer) noexcept
    {
      return write<Connection, Table>(writer, conn);
    });
}

template<typename Connection, typename Table>
CommitResult PostgresSqlppRowWriter::write(const SqlppRowWriterBase& writer, Connection& conn) noexcept
{
  try // nothrow: sqlpp11
  {
    return writer.isUpdate() ? detail::runSqlppUpdate<Connection, Table>(writer, conn) : insert<Connection, Table>(writer, conn);
  }
  catch (const std::exception& error)
  {
    return writer.failedWrite(error);
  }
}

template<typename Connection, typename Table>
CommitResult PostgresSqlppRowWriter::insert(const SqlppRowWriterBase& writer, Connection& conn)
{
  const Table table{};
  // PostgreSQL's own INSERT: unlike the generic one it supports RETURNING.
  auto statement = sqlpp::postgresql::dynamic_insert_into(conn, table).dynamic_set();
  if (const std::optional<std::string> error = detail::addInsertAssignments<Table>(statement, writer.fields()))
  {
    return CommitResult{std::nullopt, error};
  }

  // PostgreSQL answers a plain INSERT with the affected row count only, so the id is asked
  // for in the same statement: RETURNING <table>.id AS boxpp_inserted_id, whose fixed alias
  // gives the result row a member name that does not depend on the table definition.
  int64_t insertedId       = 0;
  const bool hasIntegralId = detail::withIntegralIdColumn<Table>(
    [&](const auto& idColumn)
    {
      auto rows = conn(statement.returning(idColumn.as(detail::boxppInsertedId)));
      if (!rows.empty())
      {
        insertedId = static_cast<int64_t>(rows.front().boxppInsertedId.value()); // safe: sqlpp11 result, empty() checked above
      }
    });

  if (!hasIntegralId)
  {
    conn(statement);
  }

  return CommitResult{insertedId, std::nullopt};
}

} // namespace boxpp

#endif // sqlpp11 + PostgreSQL connector available
