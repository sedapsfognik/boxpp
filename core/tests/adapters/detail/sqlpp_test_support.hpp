#pragma once

// Shared fixtures for the sqlpp11 adapter tests (MySQL and PostgreSQL).
//
// - mock_sqlpp:: mimics sqlpp11's result rows (_apply(), _alias_t, value(),
//   is_null()) without including sqlpp11, so the readers can be unit-tested
//   without a database.
// - The type lists run every database-agnostic test against both the MySQL and
//   the PostgreSQL adapter.

#include <tuple>
#include <utility>
#include <vector>

#include <boxpp/adapters/mysql/sqlpp/mysql_sqlpp_result_reader.hpp>
#include <boxpp/adapters/mysql/sqlpp/mysql_sqlpp_row_reader.hpp>
#include <boxpp/adapters/mysql/sqlpp/mysql_sqlpp_row_writer.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_result_reader.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_reader.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_writer.hpp>
#include <gtest/gtest.h>

namespace mock_sqlpp
{

/// A column alias tag `Tag` for the SQL column `sqlName`, shaped like sqlpp11's: its `_literal`
/// is a char array there, so it is one here.
#define BOXPP_MOCK_COLUMN(Tag, sqlName)                                                                                                                        \
  struct Tag                                                                                                                                                   \
  {                                                                                                                                                            \
    static constexpr const char _literal[] = sqlName; /* safe: sqlpp11's alias shape is a char array */                                                        \
  }

/// A result field that mimics sqlpp11's result_field_t.
/// AliasTag provides `_literal`, the column name (BOXPP_MOCK_COLUMN).
template<typename AliasTag, typename CppType>
struct ResultField
{
  struct _alias_t : AliasTag
  {
  };

  CppType stored{};
  bool null = false;

  CppType value() const
  {
    return stored;
  }

  bool is_null() const
  {
    return null;
  }
};

/// A result row that mimics sqlpp11's result_row_t._apply() mechanism.
template<typename... Fields>
class ResultRow
{
public:
  explicit ResultRow(Fields... fs) : fields_(std::move(fs)...)
  {
  }

  template<typename Callable>
  void _apply(const Callable& callable) const
  {
    std::apply(
      [&callable](const auto&... fs)
      {
        (callable(fs), ...);
      },
      fields_);
  }

private:
  std::tuple<Fields...> fields_;
};

template<typename... Fields>
ResultRow<Fields...> makeRow(Fields... fs)
{
  return ResultRow<Fields...>(std::move(fs)...);
}

/// A mock result set — an iterable container of rows.
template<typename Row>
struct ResultSet
{
  std::vector<Row> rows;

  auto begin()
  {
    return rows.begin();
  }

  auto end()
  {
    return rows.end();
  }

  auto begin() const
  {
    return rows.begin();
  }

  auto end() const
  {
    return rows.end();
  }
};

} // namespace mock_sqlpp

namespace sqlpp_test
{

using RowReaderTypes    = ::testing::Types<boxpp::MysqlSqlppRowReader, boxpp::PostgresSqlppRowReader>;
using ResultReaderTypes = ::testing::Types<boxpp::MysqlSqlppResultReader, boxpp::PostgresSqlppResultReader>;
using RowWriterTypes    = ::testing::Types<boxpp::MysqlSqlppRowWriter, boxpp::PostgresSqlppRowWriter>;

/// The row reader a result reader hands out for each row.
template<typename ResultReader>
struct RowReaderOf;

template<>
struct RowReaderOf<boxpp::MysqlSqlppResultReader>
{
  using type = boxpp::MysqlSqlppRowReader;
};

template<>
struct RowReaderOf<boxpp::PostgresSqlppResultReader>
{
  using type = boxpp::PostgresSqlppRowReader;
};

} // namespace sqlpp_test
