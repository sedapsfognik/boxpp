#pragma once

#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>
#include <boxpp/adapters/sql/SqlppResultReaderBase.hpp>

#include <string_view>

namespace boxpp
{

// Reads a whole PostgreSQL result set (sqlpp11) into a list model: every row is read
// by PostgresSqlppRowReader and becomes one element of the list's array field.
//
// Usage:
//   boxpp::PostgresSqlppResultReader reader((*conn)(sqlpp::select(sqlpp::all_of(t)).from(t).unconditionally()));
//   auto [list, err] = MyModelListValidator::create(reader);   // MyModelList { items: array<MyModel> }
class PostgresSqlppResultReader final : public detail::SqlppResultReaderBase<PostgresSqlppRowReader>
{
public:
  /// Reads every row of `resultSet`: the result of running a SELECT, `(*conn)(select(…))`.
  /// Taken by value: the temporary result goes straight in, and a template taking its argument
  /// by value never stands in for the copy constructor.
  template<typename ResultSet>
  explicit PostgresSqlppResultReader(ResultSet resultSet) noexcept;

  std::string_view getMimeType() const noexcept override;
};

} // namespace boxpp

#include "PostgresSqlppResultReader.tpp"
