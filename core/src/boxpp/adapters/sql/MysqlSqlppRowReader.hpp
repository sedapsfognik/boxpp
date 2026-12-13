#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/sql/SqlppRowReaderBase.hpp>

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
  /// Copies the row's fields (a sqlpp11 result row: anything with _apply()).
  template<typename Row>
  explicit MysqlSqlppRowReader(const Row& row) noexcept;

  std::string_view getMimeType() const noexcept override;

  std::optional<std::string> isBoolField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept override;

private:
  /// MySQL BOOL/BOOLEAN is TINYINT(1): a bool, or an integer holding exactly 0 or 1; nullopt
  /// for any other value or type.
  static std::optional<bool> booleanOf(const ScalarValue& value) noexcept;
};

} // namespace boxpp

#include "MysqlSqlppRowReader.tpp"
