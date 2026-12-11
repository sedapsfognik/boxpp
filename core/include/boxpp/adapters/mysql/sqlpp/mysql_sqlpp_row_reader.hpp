#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/detail/sqlpp_row_reader_base.hpp>

#include <string_view>

namespace boxpp
{

// Reads one MySQL result row (sqlpp11) into a model.
//
// Usage:
//   for (const auto& row : (*conn)(sqlpp::select(sqlpp::all_of(t)).from(t).unconditionally()))
//   {
//     boxpp::MysqlSqlppRowReader reader(row);
//     auto [model, err] = MyModelValidator::create(reader);
//   }
//
// MySQL specifics:
// - MySQL has no boolean type: BOOL/BOOLEAN is TINYINT(1), and sqlpp11-ddl2cpp
//   generates an integer column for it. A `boolean` model field therefore also
//   accepts an integer column holding 0 or 1.
class MysqlSqlppRowReader final : public detail::SqlppRowReaderBase
{
public:
  template<typename Row>
  explicit MysqlSqlppRowReader(const Row& row) noexcept : SqlppRowReaderBase(row)
  {
  }

  MysqlSqlppRowReader(const MysqlSqlppRowReader&)                = default;
  MysqlSqlppRowReader& operator=(const MysqlSqlppRowReader&)     = default;
  MysqlSqlppRowReader(MysqlSqlppRowReader&&) noexcept            = default;
  MysqlSqlppRowReader& operator=(MysqlSqlppRowReader&&) noexcept = default;
  ~MysqlSqlppRowReader() noexcept override                       = default;

  std::string_view getMimeType() const noexcept override;

  std::optional<std::string> isBoolField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept override;
};

} // namespace boxpp
