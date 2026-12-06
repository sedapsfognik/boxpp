#pragma once

#include "integer_field_validator.hpp"

#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <sstream>
#include <string>

#include <type_traits>

namespace boxpp
{

namespace detail
{

template<typename T>
inline std::optional<std::string> getIntegerFieldTyped(const IDataReader& adapter, const std::string& fieldName, std::optional<T>& out)
{
  if constexpr (std::is_same_v<T, int8_t>)
  {
    return adapter.getInt8Field(fieldName, out);
  }
  else if constexpr (std::is_same_v<T, int16_t>)
  {
    return adapter.getInt16Field(fieldName, out);
  }
  else if constexpr (std::is_same_v<T, int32_t>)
  {
    return adapter.getInt32Field(fieldName, out);
  }
  else if constexpr (std::is_same_v<T, int64_t>)
  {
    return adapter.getInt64Field(fieldName, out);
  }
  else if constexpr (std::is_same_v<T, uint8_t>)
  {
    return adapter.getUInt8Field(fieldName, out);
  }
  else if constexpr (std::is_same_v<T, uint16_t>)
  {
    return adapter.getUInt16Field(fieldName, out);
  }
  else if constexpr (std::is_same_v<T, uint32_t>)
  {
    return adapter.getUInt32Field(fieldName, out);
  }
  else if constexpr (std::is_same_v<T, uint64_t>)
  {
    return adapter.getUInt64Field(fieldName, out);
  }
  else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
  {
    std::optional<int64_t> tmp;
    if (auto err = adapter.getInt64Field(fieldName, tmp))
    {
      return err;
    }
    if (!tmp.has_value())
    {
      out = std::nullopt;
      return std::nullopt;
    }
    if (tmp.value() < static_cast<int64_t>(std::numeric_limits<T>::min()) || tmp.value() > static_cast<int64_t>(std::numeric_limits<T>::max()))
    {
      return "Value out of range";
    }
    out = static_cast<T>(tmp.value());
    return std::nullopt;
  }
  else if constexpr (std::is_integral_v<T> && std::is_unsigned_v<T>)
  {
    std::optional<uint64_t> tmp;
    if (auto err = adapter.getUInt64Field(fieldName, tmp))
    {
      return err;
    }
    if (!tmp.has_value())
    {
      out = std::nullopt;
      return std::nullopt;
    }
    if (tmp.value() > static_cast<uint64_t>(std::numeric_limits<T>::max()))
    {
      return "Value out of range";
    }
    out = static_cast<T>(tmp.value());
    return std::nullopt;
  }
  else
  {
    static_assert(std::is_integral_v<T>, "IntegerFieldValidator requires an integral T");
    return "Unsupported integer type";
  }
}

template<typename T>
inline auto printableInteger(T value)
{
  if constexpr (std::is_same_v<T, int8_t> || std::is_same_v<T, uint8_t>)
  {
    return static_cast<std::int32_t>(value);
  }
  else if constexpr (std::is_same_v<T, int16_t> || std::is_same_v<T, uint16_t>)
  {
    return static_cast<std::int32_t>(value);
  }
  else if constexpr (std::is_signed_v<T>)
  {
    return static_cast<std::int64_t>(value);
  }
  else
  {
    return static_cast<std::uint64_t>(value);
  }
}

} // namespace detail

template<typename T>
IntegerFieldValidator<T>::IntegerFieldValidator(
  const std::string& fieldName, std::optional<T> minValue, std::optional<T> maxValue, bool isOptional, bool isNullable)
  : FieldValidatorBase(fieldName, isOptional, isNullable)
  , minValue_(minValue)
  , maxValue_(maxValue)
{
}

template<typename T>
std::optional<std::string> IntegerFieldValidator<T>::validate(const IDataReader& adapter) const noexcept
{
  try
  {
    const std::string& fieldName = getFieldName();

    // First check if field is present
    if (const auto err = adapter.hasField(fieldName))
    {
      // Field missing
      if (isOptional())
      {
        return std::nullopt;
      }
      return "Field '" + fieldName + "' is missing";
    }

    // Check if field is null (must check before getting value)
    if (const auto nullErr = adapter.isNullField(fieldName); !nullErr)
    {
      // Field is null
      if (isNullable())
      {
        return std::nullopt;
      }
      return "Field '" + fieldName + "' cannot be null";
    }

    // Field is present and not null, get the value
    std::optional<T> value;
    if (const auto err = detail::getIntegerFieldTyped(adapter, fieldName, value))
    {
      return "Field '" + fieldName + "' error: " + err.value();
    }

    // Value should be present since field exists and is not null
    if (!value.has_value())
    {
      return "Field '" + fieldName + "' could not be read";
    }

    if (minValue_ && value.value() < minValue_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' value " << detail::printableInteger(value.value()) << " is less than minimum allowed value "
          << detail::printableInteger(minValue_.value());
      return oss.str();
    }

    if (maxValue_ && value.value() > maxValue_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' value " << detail::printableInteger(value.value()) << " is greater than maximum allowed value "
          << detail::printableInteger(maxValue_.value());
      return oss.str();
    }

    return std::nullopt;
  }
  catch (const std::exception& e)
  {
    return std::string("Integer validator threw exception: ") + e.what();
  }
  catch (...)
  {
    return std::string("Integer validator threw unknown exception");
  }
}

template<typename T>
std::optional<std::string> IntegerFieldValidator<T>::validateValue(T value) const noexcept
{
  try
  {
    const std::string& fieldName = getFieldName();

    if (minValue_ && value < minValue_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' value " << detail::printableInteger(value) << " is less than minimum allowed value "
          << detail::printableInteger(minValue_.value());
      return oss.str();
    }

    if (maxValue_ && value > maxValue_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' value " << detail::printableInteger(value) << " is greater than maximum allowed value "
          << detail::printableInteger(maxValue_.value());
      return oss.str();
    }

    return std::nullopt;
  }
  catch (const std::exception& e)
  {
    return std::string("Integer validator threw exception: ") + e.what();
  }
  catch (...)
  {
    return std::string("Integer validator threw unknown exception");
  }
}

} // namespace boxpp
