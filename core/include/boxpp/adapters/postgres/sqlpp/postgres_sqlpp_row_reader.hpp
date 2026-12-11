#pragma once

#include <boxpp/adapters/detail/sqlpp_row_reader_base.hpp>

#include <string_view>

namespace boxpp
{

// Reads one PostgreSQL result row (sqlpp11) into a model.
//
// Usage:
//   for (const auto& row : (*conn)(sqlpp::select(sqlpp::all_of(t)).from(t).unconditionally()))
//   {
//     boxpp::PostgresSqlppRowReader reader(row);
//     auto [model, err] = MyModelValidator::create(reader);
//   }
//
// PostgreSQL specifics:
// - BOOLEAN is a real type, so a `boolean` model field requires a boolean
//   column; an integer column is a type mismatch (unlike MysqlSqlppRowReader).
// - There are no unsigned integer types: unsigned model fields (u8…u64) are read
//   from signed columns with a range check (a negative value is an error).
// - JSON/JSONB columns arrive as text and feed nested-object and array fields.
class PostgresSqlppRowReader final : public detail::SqlppRowReaderBase
{
public:
  template<typename Row>
  explicit PostgresSqlppRowReader(const Row& row) noexcept : SqlppRowReaderBase(row)
  {
  }

  PostgresSqlppRowReader(const PostgresSqlppRowReader&)                = default;
  PostgresSqlppRowReader& operator=(const PostgresSqlppRowReader&)     = default;
  PostgresSqlppRowReader(PostgresSqlppRowReader&&) noexcept            = default;
  PostgresSqlppRowReader& operator=(PostgresSqlppRowReader&&) noexcept = default;
  ~PostgresSqlppRowReader() noexcept override                          = default;

  std::string_view getMimeType() const noexcept override
  {
    return "application/x-postgres-row";
  }
};

} // namespace boxpp
