#pragma once

#if __has_include(<sqlpp11/insert.h>)

#include <boxpp/adapters/sql/detail/SqlppWrite.hpp>
#include <sqlpp11/insert.h>

namespace boxpp
{

template<typename Connection, typename Table>
MysqlSqlppRowWriter::MysqlSqlppRowWriter(Connection& conn, const Table& /*table*/) noexcept
{
  setExecutor(
    [&conn](const SqlppRowWriterBase& writer) noexcept
    {
      return write<Connection, Table>(writer, conn);
    });
}

template<typename Connection, typename Table>
MysqlSqlppRowWriter::MysqlSqlppRowWriter(Connection& conn, const Table& /*table*/, const uint64_t updateId) noexcept : SqlppRowWriterBase(updateId)
{
  setExecutor(
    [&conn](const SqlppRowWriterBase& writer) noexcept
    {
      return write<Connection, Table>(writer, conn);
    });
}

template<typename Connection, typename Table>
CommitResult MysqlSqlppRowWriter::write(const SqlppRowWriterBase& writer, Connection& conn) noexcept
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
CommitResult MysqlSqlppRowWriter::insert(const SqlppRowWriterBase& writer, Connection& conn)
{
  const Table table{};
  auto statement = sqlpp::dynamic_insert_into(conn, table).dynamic_set();
  if (const std::optional<std::string> error = detail::addInsertAssignments<Table>(statement, writer.fields()))
  {
    return CommitResult{std::nullopt, error};
  }

  // The MySQL connector returns mysql_insert_id() for an INSERT.
  return CommitResult{static_cast<int64_t>(conn(statement)), std::nullopt};
}

} // namespace boxpp

#endif // __has_include(<sqlpp11/insert.h>)
