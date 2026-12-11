#pragma once

#include <chrono>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include <boxpp/adapters/data_reader.hpp>

#include <string_view>
#include <type_traits>

namespace boxpp
{
namespace detail
{

// Database-agnostic part of the sqlpp11 row readers.
//
// Not used directly: pick the reader for the database the row came from —
// MysqlSqlppRowReader (<boxpp/adapters/mysql/sqlpp/mysql_sqlpp_row_reader.hpp>)
// or PostgresSqlppRowReader (<boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_reader.hpp>).
// Copies every non-NULL field of a sqlpp11 result row (anything with _apply())
// into a name → scalar map; SQL NULL is treated as "field absent".
class SqlppRowReaderBase : public IDataReader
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
  std::unique_ptr<IDataReader> getArrayFieldElement(std::string_view fieldName, std::uint64_t index) const noexcept override;

  std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept override;
  std::unique_ptr<IDataReader> getNestedObjectField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

protected:
  using ScalarValue = std::variant<int8_t, int16_t, int32_t, int64_t, uint8_t, uint16_t, uint32_t, uint64_t, std::string, bool, float, double>;

  template<typename Row>
  explicit SqlppRowReaderBase(const Row& row) noexcept;

  SqlppRowReaderBase(const SqlppRowReaderBase&)                = default;
  SqlppRowReaderBase& operator=(const SqlppRowReaderBase&)     = default;
  SqlppRowReaderBase(SqlppRowReaderBase&&) noexcept            = default;
  SqlppRowReaderBase& operator=(SqlppRowReaderBase&&) noexcept = default;

  /// The stored value of a non-NULL field, or nullptr when the field is absent/NULL.
  const ScalarValue* findScalar(std::string_view fieldName) const noexcept;

private:
  std::map<std::string, ScalarValue, std::less<>> scalars_;

  bool fieldExists(std::string_view name) const noexcept;

  /// A JSON reader for a JSON text column, keyed by the field's own name.
  std::optional<std::string> jsonFieldReader(std::string_view fieldName, std::unique_ptr<IDataReader>& reader) const noexcept;

  template<typename Target>
  std::optional<std::string> getNumericField(std::string_view fieldName, std::optional<Target>& value) const noexcept;

  template<typename T>
  void storeValue(const std::string& name, T&& value) noexcept;
};

template<typename Target>
struct NumericExtractor
{
  std::optional<Target> result;
  std::optional<std::string> error;

  template<typename Source>
  void operator()(const Source& src) noexcept
  {
    if constexpr (std::is_same_v<Source, std::string> || std::is_same_v<Source, bool>)
    {
      error = std::string("Type mismatch: expected numeric, got ") + (std::is_same_v<Source, std::string> ? "string" : "bool");
    }
    else if constexpr (std::is_arithmetic_v<Source> && std::is_arithmetic_v<Target>)
    {
      if constexpr (std::is_integral_v<Target> && std::is_floating_point_v<Source>)
      {
        const auto tgtVal = static_cast<Target>(src);
        if (src != static_cast<Source>(tgtVal))
        {
          error = "Value cannot be exactly represented in target integer type";
          return;
        }
        result = tgtVal;
      }
      else if constexpr (std::is_integral_v<Target> && std::is_integral_v<Source>)
      {
        if constexpr (std::is_signed_v<Source> && std::is_unsigned_v<Target>)
        {
          if (src < 0)
          {
            error = "Negative value cannot be stored in unsigned type";
            return;
          }
          if (static_cast<uint64_t>(src) > static_cast<uint64_t>(std::numeric_limits<Target>::max()))
          {
            error = "Value out of range for target type";
            return;
          }
          result = static_cast<Target>(src);
        }
        else if constexpr (std::is_unsigned_v<Source> && std::is_signed_v<Target>)
        {
          if (static_cast<uint64_t>(src) > static_cast<uint64_t>(std::numeric_limits<Target>::max()))
          {
            error = "Value out of range for target type";
            return;
          }
          result = static_cast<Target>(src);
        }
        else
        {
          const auto srcLD = static_cast<long double>(src);
          if (srcLD < static_cast<long double>(std::numeric_limits<Target>::min()) || srcLD > static_cast<long double>(std::numeric_limits<Target>::max()))
          {
            error = "Value out of range for target type";
            return;
          }
          result = static_cast<Target>(src);
        }
      }
      else
      {
        result = static_cast<Target>(src);
      }
    }
    else
    {
      error = "Type mismatch: cannot convert to numeric";
    }
  }
};

template<typename T>
struct IsTimePoint : std::false_type
{
};

template<typename Clock, typename Duration>
struct IsTimePoint<std::chrono::time_point<Clock, Duration>> : std::true_type
{
};

template<typename T>
struct IsDuration : std::false_type
{
};

template<typename Rep, typename Period>
struct IsDuration<std::chrono::duration<Rep, Period>> : std::true_type
{
};

template<typename Target>
std::optional<std::string> SqlppRowReaderBase::getNumericField(std::string_view fieldName, std::optional<Target>& value) const noexcept
{
  const auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  NumericExtractor<Target> extractor;
  std::visit(extractor, it->second);

  if (extractor.error)
  {
    return "Field '" + std::string(fieldName) + "': " + *extractor.error;
  }
  value = extractor.result;
  return std::nullopt;
}

template<typename T>
void SqlppRowReaderBase::storeValue(const std::string& name, T&& value) noexcept
{
  using D = std::decay_t<T>;

  if constexpr (std::is_same_v<D, int8_t> || std::is_same_v<D, int16_t> || std::is_same_v<D, int32_t> || std::is_same_v<D, int64_t> ||
                std::is_same_v<D, uint8_t> || std::is_same_v<D, uint16_t> || std::is_same_v<D, uint32_t> || std::is_same_v<D, uint64_t> ||
                std::is_same_v<D, float> || std::is_same_v<D, double> || std::is_same_v<D, bool>)
  {
    scalars_.insert_or_assign(name, ScalarValue{static_cast<D>(value)});
  }
  else if constexpr (std::is_same_v<D, std::string>)
  {
    scalars_.insert_or_assign(name, ScalarValue{std::forward<T>(value)});
  }
  else if constexpr (std::is_convertible_v<D, std::string>)
  {
    scalars_.insert_or_assign(name, ScalarValue{std::string(std::forward<T>(value))});
  }
  else if constexpr (IsTimePoint<D>::value)
  {
    // boxpp's `timestamp`: milliseconds since the Unix epoch, whatever the
    // column's precision (sqlpp11 gives microseconds for DATETIME/TIMESTAMP,
    // days for DATE).
    const auto ms = std::chrono::floor<std::chrono::milliseconds>(value.time_since_epoch());
    scalars_.insert_or_assign(name, ScalarValue{static_cast<int64_t>(ms.count())});
  }
  else if constexpr (IsDuration<D>::value)
  {
    // boxpp's `ms`: a duration in milliseconds.
    const auto ms = std::chrono::floor<std::chrono::milliseconds>(value);
    scalars_.insert_or_assign(name, ScalarValue{static_cast<int64_t>(ms.count())});
  }
  else if constexpr (std::is_integral_v<D> && !std::is_same_v<D, bool> && std::is_signed_v<D>)
  {
    scalars_.insert_or_assign(name, ScalarValue{static_cast<int64_t>(value)});
  }
  else if constexpr (std::is_integral_v<D> && !std::is_same_v<D, bool> && std::is_unsigned_v<D>)
  {
    scalars_.insert_or_assign(name, ScalarValue{static_cast<uint64_t>(value)});
  }
  else if constexpr (std::is_floating_point_v<D>)
  {
    scalars_.insert_or_assign(name, ScalarValue{static_cast<double>(value)});
  }
  else
  {
  }
}

template<typename Row>
SqlppRowReaderBase::SqlppRowReaderBase(const Row& row) noexcept
{
  row._apply(
    [this](const auto& field)
    {
      using Field = std::decay_t<decltype(field)>;
      const std::string name(Field::_alias_t::_literal);
      if (field.is_null())
      {
        return;
      }
      storeValue(name, field.value());
    });
}

} // namespace detail
} // namespace boxpp
