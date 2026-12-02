#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/adapters/sqlpp/sqlpp_row_reader.hpp>

#include <string_view>

namespace boxpp
{

// Usage:
//   auto result = (*db)(sqlpp::select(sqlpp::all_of(table)).from(table).unconditionally());
//   SqlppResultReader reader(result);
//   auto [list, err] = MyListValidator::create(reader);
class SqlppResultReader : public IDataReader
{
public:
  ~SqlppResultReader() noexcept override = default;

  SqlppResultReader(const SqlppResultReader&)                = default;
  SqlppResultReader& operator=(const SqlppResultReader&)     = default;
  SqlppResultReader(SqlppResultReader&&) noexcept            = default;
  SqlppResultReader& operator=(SqlppResultReader&&) noexcept = default;

  template<typename ResultSet>
  explicit SqlppResultReader(ResultSet&& resultSet);

  std::string_view getMimeType() const override;

  std::optional<std::string> hasField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> isNullField(std::string_view fieldName) const noexcept override;

  std::optional<std::string> getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept override;
  std::optional<std::string> getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept override;
  std::optional<std::string> getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept override;
  std::optional<std::string> getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept override;

  std::optional<std::string> getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept override;
  std::optional<std::string> getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept override;
  std::optional<std::string> getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept override;
  std::optional<std::string> getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept override;

  std::optional<std::string> isStringField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

  std::optional<std::string> isBoolField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept override;

  std::optional<std::string> getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept override;
  std::optional<std::string> getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept override;

  std::optional<std::string> isArrayField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getArrayFieldSize(std::string_view fieldName, size_t& size) const noexcept override;
  std::unique_ptr<IDataReader> getArrayFieldElement(std::string_view fieldName, size_t index) const noexcept override;

  std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept override;
  std::unique_ptr<IDataReader> getNestedObjectField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

  size_t size() const noexcept;

private:
  std::vector<SqlppRowReader> rows_;
};

template<typename ResultSet>
SqlppResultReader::SqlppResultReader(ResultSet&& resultSet)
{
  for (const auto& row : resultSet)
  {
    rows_.emplace_back(row);
  }
}

} // namespace boxpp
