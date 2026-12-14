#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/adapters/DataReader.hpp>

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
class SqlppResultReaderBase : public DataReader
{
public:
  ~SqlppResultReaderBase() noexcept override = default;

  std::optional<std::string> hasField(std::string_view /*fieldName*/) const noexcept override;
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
  std::optional<std::string> isArrayField(std::string_view /*fieldName*/) const noexcept override;
  std::optional<std::string> getArrayFieldSize(std::string_view /*fieldName*/, std::uint64_t& size) const noexcept override;
  std::unique_ptr<DataReader> getArrayFieldElement(std::string_view /*fieldName*/, std::uint64_t index) const noexcept override;
  std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept override;
  std::unique_ptr<DataReader> getNestedObjectField(std::string_view /*fieldName*/) const noexcept override;
  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

  std::uint64_t size() const noexcept;

protected:
  /// Reads every row of `resultSet` (a sqlpp11 result, or anything iterable over rows).
  template<typename ResultSet>
  explicit SqlppResultReaderBase(ResultSet& resultSet) noexcept;

  SqlppResultReaderBase(const SqlppResultReaderBase& other)                = default;
  SqlppResultReaderBase& operator=(const SqlppResultReaderBase& other)     = default;
  SqlppResultReaderBase(SqlppResultReaderBase&& other) noexcept            = default;
  SqlppResultReaderBase& operator=(SqlppResultReaderBase&& other) noexcept = default;

private:
  static std::optional<std::string> notFound(std::string_view fieldName) noexcept;

  template<typename T>
  static std::optional<std::string> noScalar(std::string_view fieldName, std::optional<T>& value) noexcept;

  std::vector<RowReader> rows_;
};

} // namespace detail
} // namespace boxpp

#include "SqlppResultReaderBase.tpp"
