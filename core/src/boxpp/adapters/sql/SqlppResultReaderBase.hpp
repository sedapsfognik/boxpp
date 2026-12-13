#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/IDataReader.hpp>

#include <string_view>

namespace boxpp
{
namespace detail
{

// Database-agnostic part of the sqlpp11 result-set readers.
//
// Not used directly: pick the reader for the database the result came from —
// MysqlSqlppResultReader or PostgresSqlppResultReader. RowReader is that
// database's row reader; every row of the result set becomes one RowReader.
//
// A result set is presented as a *list model*: any array field name resolves
// to the rows (e.g. `items` of a `XxxList { items: array<Xxx> }` spec), and no
// scalar field exists at the top level.
template<typename RowReader>
class SqlppResultReaderBase : public IDataReader
{
public:
  ~SqlppResultReaderBase() noexcept override = default;

  std::optional<std::string> hasField(std::string_view /*fieldName*/) const noexcept override
  {
    return std::nullopt;
  }

  std::optional<std::string> isNullField(std::string_view fieldName) const noexcept override
  {
    return "Field '" + std::string(fieldName) + "' is not null";
  }

  std::optional<std::string> getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> isStringField(std::string_view fieldName) const noexcept override
  {
    return notFound(fieldName);
  }

  std::optional<std::string> getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> isBoolField(std::string_view fieldName) const noexcept override
  {
    return notFound(fieldName);
  }

  std::optional<std::string> getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept override
  {
    return noScalar(fieldName, value);
  }

  std::optional<std::string> isArrayField(std::string_view /*fieldName*/) const noexcept override
  {
    return std::nullopt;
  }

  std::optional<std::string> getArrayFieldSize(std::string_view /*fieldName*/, std::uint64_t& size) const noexcept override
  {
    size = rows_.size();
    return std::nullopt;
  }

  std::unique_ptr<IDataReader> getArrayFieldElement(std::string_view /*fieldName*/, std::uint64_t index) const noexcept override
  {
    const auto* const row = elementAt(rows_, index);
    return row == nullptr ? nullptr : std::make_unique<RowReader>(*row);
  }

  std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept override
  {
    return "Field '" + std::string(fieldName) + "' is not a nested object";
  }

  std::unique_ptr<IDataReader> getNestedObjectField(std::string_view /*fieldName*/) const noexcept override
  {
    return nullptr;
  }

  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override
  {
    return getStringField(fieldName, value);
  }

  std::uint64_t size() const noexcept
  {
    return rows_.size();
  }

protected:
  template<typename ResultSet>
  explicit SqlppResultReaderBase(ResultSet&& resultSet) noexcept
  {
    for (const auto& row : resultSet)
    {
      rows_.emplace_back(row);
    }
  }

  SqlppResultReaderBase(const SqlppResultReaderBase&)                = default;
  SqlppResultReaderBase& operator=(const SqlppResultReaderBase&)     = default;
  SqlppResultReaderBase(SqlppResultReaderBase&&) noexcept            = default;
  SqlppResultReaderBase& operator=(SqlppResultReaderBase&&) noexcept = default;

private:
  static std::optional<std::string> notFound(std::string_view fieldName) noexcept
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  template<typename T>
  static std::optional<std::string> noScalar(std::string_view fieldName, std::optional<T>& value) noexcept
  {
    value = std::nullopt;
    return notFound(fieldName);
  }

  std::vector<RowReader> rows_;
};

} // namespace detail
} // namespace boxpp
