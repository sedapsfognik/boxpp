#pragma once

#include <cstdint>

#include <boxpp/adapters/detail/sqlpp_row_writer_base.hpp>

#include <string_view>

namespace boxpp
{

// Writes a model into a MySQL table (sqlpp11) as one INSERT or UPDATE.
//
// Usage (insert):
//   boxpp::MysqlSqlppRowWriter writer(*conn, table);
//   writer.skip({ "id", "created_at" });
//   auto result = CreateXxxRequestValidator::write(model, writer);
//   if (result.error) { /* handle */ }
//   auto insertedId = *result.id;                 // AUTO_INCREMENT value
//
// Usage (update):
//   boxpp::MysqlSqlppRowWriter writer(*conn, table, rowId);   // UPDATE ... WHERE id = rowId
//
// MySQL specifics:
// - The inserted row id is the connection's LAST_INSERT_ID (mysql_insert_id()).
class MysqlSqlppRowWriter final : public detail::SqlppRowWriterBase
{
public:
  /// Collects fields only; commit() does nothing until an executor is set.
  MysqlSqlppRowWriter() = default;

  /// Update mode without a connection (see setExecutor()).
  explicit MysqlSqlppRowWriter(uint64_t id) noexcept : SqlppRowWriterBase(id)
  {
  }

  /// Insert into `table` on `conn` (a sqlpp::mysql::connection).
  template<typename Connection, typename Table>
  MysqlSqlppRowWriter(Connection& conn, const Table& table) noexcept;

  /// Update the row `updateId` of `table` on `conn`.
  template<typename Connection, typename Table>
  MysqlSqlppRowWriter(Connection& conn, const Table& table, uint64_t updateId) noexcept;

  MysqlSqlppRowWriter(MysqlSqlppRowWriter&&)            = default;
  MysqlSqlppRowWriter& operator=(MysqlSqlppRowWriter&&) = default;
  ~MysqlSqlppRowWriter() noexcept override              = default;

  std::string_view getMimeType() const noexcept override
  {
    return "application/x-mysql-row";
  }
};

} // namespace boxpp

#if __has_include(<sqlpp11/insert.h>)

namespace boxpp
{
namespace detail
{

struct MysqlInsertPolicy
{
  template<typename Connection, typename Table>
  static auto makeInsert(Connection& conn, const Table& table)
  {
    return sqlpp::dynamic_insert_into(conn, table).dynamic_set();
  }

  template<typename Table, typename Connection, typename Stmt>
  static int64_t insert(Connection& conn, Stmt& stmt, const SqlppRowWriterBase& /*writer*/)
  {
    // The MySQL connector returns mysql_insert_id() for an INSERT.
    return static_cast<int64_t>(conn(stmt));
  }
};

} // namespace detail

template<typename Connection, typename Table>
MysqlSqlppRowWriter::MysqlSqlppRowWriter(Connection& conn, const Table& /*table*/) noexcept
{
  setExecutor(
    [&conn](const SqlppRowWriterBase& w) noexcept -> CommitResult
    {
      return detail::executeSqlppWrite<Connection, Table, detail::MysqlInsertPolicy>(w, conn);
    });
}

template<typename Connection, typename Table>
MysqlSqlppRowWriter::MysqlSqlppRowWriter(Connection& conn, const Table& /*table*/, uint64_t updateId) noexcept : SqlppRowWriterBase(updateId)
{
  setExecutor(
    [&conn](const SqlppRowWriterBase& w) noexcept -> CommitResult
    {
      return detail::executeSqlppWrite<Connection, Table, detail::MysqlInsertPolicy>(w, conn);
    });
}

} // namespace boxpp

#endif // __has_include(<sqlpp11/insert.h>)
