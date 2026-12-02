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

// Usage:
//   for (const auto& row :
//   (*db)(sqlpp::select(sqlpp::all_of(table)).from(table).unconditionally()))
//   {
//       SqlppRowReader reader(row);
//       auto [model, err] = MyModelValidator::create(reader);
//   }
class SqlppRowReader : public IDataReader
{
public:
  ~SqlppRowReader() noexcept override = default;

  SqlppRowReader(const SqlppRowReader&)                = default;
  SqlppRowReader& operator=(const SqlppRowReader&)     = default;
  SqlppRowReader(SqlppRowReader&&) noexcept            = default;
  SqlppRowReader& operator=(SqlppRowReader&&) noexcept = default;

  template<typename Row>
  explicit SqlppRowReader(const Row& row);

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

private:
  using ScalarValue = std::variant<int8_t, int16_t, int32_t, int64_t, uint8_t, uint16_t, uint32_t, uint64_t, std::string, bool, float, double>;

  std::map<std::string, ScalarValue, std::less<>> scalars_;

  bool fieldExists(std::string_view name) const noexcept;

  template<typename Target>
  std::optional<std::string> getNumericField(std::string_view fieldName, std::optional<Target>& value) const noexcept;

  template<typename T>
  void storeValue(const std::string& name, T&& value);
};

namespace detail
{

template<typename Target>
struct NumericExtractor
{
  std::optional<Target> result;
  std::optional<std::string> error;

  template<typename Source>
  void operator()(const Source& src)
  {
    if constexpr (std::is_same_v<Source, std::string> || std::is_same_v<Source, bool>)
    {
      error = std::string("Type mismatch: expected numeric, got ") + (std::is_same_v<Source, std::string> ? "string" : "bool");
    }
    else if constexpr (std::is_arithmetic_v<Source> && std::is_arithmetic_v<Target>)
    {
      if constexpr (std::is_integral_v<Target> && std::is_floating_point_v<Source>)
      {
        auto tgtVal = static_cast<Target>(src);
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
          auto srcLD = static_cast<long double>(src);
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
struct is_time_point : std::false_type
{
};
template<typename Clock, typename Duration>
struct is_time_point<std::chrono::time_point<Clock, Duration>> : std::true_type
{
};

template<typename T>
struct is_duration : std::false_type
{
};
template<typename Rep, typename Period>
struct is_duration<std::chrono::duration<Rep, Period>> : std::true_type
{
};

} // namespace detail

template<typename Target>
std::optional<std::string> SqlppRowReader::getNumericField(std::string_view fieldName, std::optional<Target>& value) const noexcept
{
  auto it = scalars_.find(fieldName);
  if (it == scalars_.end())
  {
    value = std::nullopt;
    return std::nullopt;
  }

  detail::NumericExtractor<Target> extractor;
  std::visit(extractor, it->second);

  if (extractor.error)
  {
    return "Field '" + std::string(fieldName) + "': " + *extractor.error;
  }
  value = extractor.result;
  return std::nullopt;
}

template<typename T>
void SqlppRowReader::storeValue(const std::string& name, T&& value)
{
  using D = std::decay_t<T>;

  if constexpr (std::is_same_v<D, int8_t> || std::is_same_v<D, int16_t> || std::is_same_v<D, int32_t> || std::is_same_v<D, int64_t> ||
                std::is_same_v<D, uint8_t> || std::is_same_v<D, uint16_t> || std::is_same_v<D, uint32_t> || std::is_same_v<D, uint64_t> ||
                std::is_same_v<D, float> || std::is_same_v<D, double> || std::is_same_v<D, bool>)
  {
    scalars_.insert_or_assign(name, ScalarValue{ static_cast<D>(value) });
  }
  else if constexpr (std::is_same_v<D, std::string>)
  {
    scalars_.insert_or_assign(name, ScalarValue{ std::forward<T>(value) });
  }
  else if constexpr (std::is_convertible_v<D, std::string>)
  {
    scalars_.insert_or_assign(name, ScalarValue{ std::string(std::forward<T>(value)) });
  }
  else if constexpr (detail::is_time_point<D>::value)
  {
    scalars_.insert_or_assign(name, ScalarValue{ static_cast<int64_t>(value.time_since_epoch().count()) });
  }
  else if constexpr (detail::is_duration<D>::value)
  {
    scalars_.insert_or_assign(name, ScalarValue{ static_cast<int64_t>(value.count()) });
  }
  else if constexpr (std::is_integral_v<D> && !std::is_same_v<D, bool> && std::is_signed_v<D>)
  {
    scalars_.insert_or_assign(name, ScalarValue{ static_cast<int64_t>(value) });
  }
  else if constexpr (std::is_integral_v<D> && !std::is_same_v<D, bool> && std::is_unsigned_v<D>)
  {
    scalars_.insert_or_assign(name, ScalarValue{ static_cast<uint64_t>(value) });
  }
  else if constexpr (std::is_floating_point_v<D>)
  {
    scalars_.insert_or_assign(name, ScalarValue{ static_cast<double>(value) });
  }
  else
  {
  }
}

template<typename Row>
SqlppRowReader::SqlppRowReader(const Row& row)
{
  row._apply(
    [this](const auto& field)
    {
      using Field = std::decay_t<decltype(field)>;
      std::string name(Field::_alias_t::_literal);
      if (field.is_null())
      {
        return;
      }
      storeValue(name, field.value());
    });
}

} // namespace boxpp
