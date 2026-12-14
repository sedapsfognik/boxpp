#pragma once

#include <cstdint>

#include <boxpp/adapters/sql/SqlppRowWriterBase.hpp>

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
  MysqlSqlppRowWriter() noexcept = default;

  /// Update mode without a connection (see setExecutor()).
  explicit MysqlSqlppRowWriter(uint64_t id) noexcept;

  /// Insert into `table` on `conn` (a sqlpp::mysql::connection).
  template<typename Connection, typename Table>
  MysqlSqlppRowWriter(Connection& conn, const Table& table) noexcept;

  /// Update the row `updateId` of `table` on `conn`.
  template<typename Connection, typename Table>
  MysqlSqlppRowWriter(Connection& conn, const Table& table, uint64_t updateId) noexcept;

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

#include "MysqlSqlppRowWriter.tpp"
