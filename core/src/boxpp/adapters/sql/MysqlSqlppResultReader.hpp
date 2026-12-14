#pragma once

#include <boxpp/adapters/sql/MysqlSqlppRowReader.hpp>
#include <boxpp/adapters/sql/SqlppResultReaderBase.hpp>

#include <string_view>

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
  /// Reads every row of `resultSet`: the result of running a SELECT, `(*conn)(select(…))`.
  /// Taken by value: the temporary result goes straight in, and a template taking its argument
  /// by value never stands in for the copy constructor.
  template<typename ResultSet>
  explicit MysqlSqlppResultReader(ResultSet resultSet) noexcept;

  std::string_view getMimeType() const noexcept override;
};

} // namespace boxpp

#include "MysqlSqlppResultReader.tpp"
