#pragma once

#include <boxpp/adapters/detail/sqlpp_result_reader_base.hpp>
#include <boxpp/adapters/mysql/sqlpp/mysql_sqlpp_row_reader.hpp>

#include <string_view>
#include <type_traits>

namespace boxpp
{

// Reads a whole MySQL result set (sqlpp11) into a list model: every row is read
// by MysqlSqlppRowReader and becomes one element of the list's array field.
//
// Usage:
//   boxpp::MysqlSqlppResultReader reader((*conn)(sqlpp::select(sqlpp::all_of(t)).from(t).unconditionally()));
//   auto [list, err] = MyModelListValidator::create(reader);   // MyModelList { items: array<MyModel> }
class MysqlSqlppResultReader final : public detail::SqlppResultReaderBase<MysqlSqlppRowReader>
{
public:
  template<typename ResultSet, typename = std::enable_if_t<!std::is_same_v<std::decay_t<ResultSet>, MysqlSqlppResultReader>>>
  explicit MysqlSqlppResultReader(ResultSet&& resultSet) noexcept : SqlppResultReaderBase(resultSet)
  {
  }

  MysqlSqlppResultReader(const MysqlSqlppResultReader&)                = default;
  MysqlSqlppResultReader& operator=(const MysqlSqlppResultReader&)     = default;
  MysqlSqlppResultReader(MysqlSqlppResultReader&&) noexcept            = default;
  MysqlSqlppResultReader& operator=(MysqlSqlppResultReader&&) noexcept = default;
  ~MysqlSqlppResultReader() noexcept override                          = default;

  std::string_view getMimeType() const noexcept override
  {
    return "application/x-mysql-result";
  }
};

} // namespace boxpp
