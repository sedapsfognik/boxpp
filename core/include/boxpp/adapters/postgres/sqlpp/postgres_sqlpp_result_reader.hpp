#pragma once

#include <boxpp/adapters/detail/sqlpp_result_reader_base.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_reader.hpp>

#include <string_view>
#include <type_traits>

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
  template<typename ResultSet, typename = std::enable_if_t<!std::is_same_v<std::decay_t<ResultSet>, PostgresSqlppResultReader>>>
  explicit PostgresSqlppResultReader(ResultSet&& resultSet) noexcept : SqlppResultReaderBase(resultSet)
  {
  }

  PostgresSqlppResultReader(const PostgresSqlppResultReader&)                = default;
  PostgresSqlppResultReader& operator=(const PostgresSqlppResultReader&)     = default;
  PostgresSqlppResultReader(PostgresSqlppResultReader&&) noexcept            = default;
  PostgresSqlppResultReader& operator=(PostgresSqlppResultReader&&) noexcept = default;
  ~PostgresSqlppResultReader() noexcept override                             = default;

  std::string_view getMimeType() const noexcept override
  {
    return "application/x-postgres-result";
  }
};

} // namespace boxpp
