#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include <boxpp/adapters/DataReader.hpp>

#include <string_view>

namespace boxpp
{
namespace detail
{

// Database-agnostic part of the sqlpp11 row readers.
//
// Not used directly: pick the reader for the database the row came from —
// MysqlSqlppRowReader (<boxpp/adapters/sql/MysqlSqlppRowReader.hpp>)
// or PostgresSqlppRowReader (<boxpp/adapters/sql/PostgresSqlppRowReader.hpp>).
// Copies every non-NULL field of a sqlpp11 result row (anything with _apply())
// into a name → scalar map; SQL NULL is treated as "field absent".
class SqlppRowReaderBase : public DataReader
{
public:
  ~SqlppRowReaderBase() noexcept override = default;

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
  std::optional<std::string> getArrayFieldSize(std::string_view fieldName, std::uint64_t& size) const noexcept override;
  std::unique_ptr<DataReader> getArrayFieldElement(std::string_view fieldName, std::uint64_t index) const noexcept override;

  std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept override;
  std::unique_ptr<DataReader> getNestedObjectField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

protected:
  using ScalarValue = std::variant<int8_t, int16_t, int32_t, int64_t, uint8_t, uint16_t, uint32_t, uint64_t, std::string, bool, float, double>;

  template<typename Row>
  explicit SqlppRowReaderBase(const Row& row) noexcept;

  SqlppRowReaderBase(const SqlppRowReaderBase& other)                = default;
  SqlppRowReaderBase& operator=(const SqlppRowReaderBase& other)     = default;
  SqlppRowReaderBase(SqlppRowReaderBase&& other) noexcept            = default;
  SqlppRowReaderBase& operator=(SqlppRowReaderBase&& other) noexcept = default;

  /// The stored value of a non-NULL field, or nullptr when the field is absent/NULL.
  const ScalarValue* findScalar(std::string_view fieldName) const noexcept;

private:
  std::map<std::string, ScalarValue, std::less<>> scalars_;

  bool fieldExists(std::string_view name) const noexcept;

  /// A JSON reader for a JSON text column, keyed by the field's own name.
  std::optional<std::string> jsonFieldReader(std::string_view fieldName, std::unique_ptr<DataReader>& reader) const noexcept;

  /// The stored field as a Target number (one of the eight integers, float or double).
  template<typename Target>
  std::optional<std::string> getNumericField(std::string_view fieldName, std::optional<Target>& value) const noexcept;

  /// Stores one field of a sqlpp11 result row, unless it is SQL NULL.
  template<typename Field>
  void storeField(const Field& field) noexcept;

  // A column's value by its C++ type. Narrower integers keep their type; text is a string.
  void storeValue(const std::string& name, bool value) noexcept;
  void storeValue(const std::string& name, int8_t value) noexcept;
  void storeValue(const std::string& name, int16_t value) noexcept;
  void storeValue(const std::string& name, int32_t value) noexcept;
  void storeValue(const std::string& name, int64_t value) noexcept;
  void storeValue(const std::string& name, uint8_t value) noexcept;
  void storeValue(const std::string& name, uint16_t value) noexcept;
  void storeValue(const std::string& name, uint32_t value) noexcept;
  void storeValue(const std::string& name, uint64_t value) noexcept;
  void storeValue(const std::string& name, float value) noexcept;
  void storeValue(const std::string& name, double value) noexcept;
  void storeValue(const std::string& name, const std::string& value) noexcept;

  /// boxpp's `timestamp`: milliseconds since the Unix epoch, whatever the column's precision
  /// (sqlpp11 gives microseconds for DATETIME/TIMESTAMP, days for DATE).
  template<typename Clock, typename Duration>
  void storeValue(const std::string& name, const std::chrono::time_point<Clock, Duration>& value) noexcept;

  /// boxpp's `ms`: a duration (a TIME column) in milliseconds.
  template<typename Rep, typename Period>
  void storeValue(const std::string& name, const std::chrono::duration<Rep, Period>& value) noexcept;

  /// Any other column type (a blob…) has no model field type: the field is left out.
  template<typename Other>
  void storeValue(const std::string& name, const Other& value) noexcept;
};

} // namespace detail
} // namespace boxpp

#include "SqlppRowReaderBase.tpp"
