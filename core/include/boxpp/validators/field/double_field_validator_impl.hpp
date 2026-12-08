#pragma once

#include "double_field_validator.hpp"

#include <exception>
#include <sstream>

namespace boxpp
{

template<typename T>
inline DoubleFieldValidator<T>::DoubleFieldValidator(
  const std::string& fieldName, std::optional<T> minValue, std::optional<T> maxValue, bool isOptional, bool isNullable)
  : FieldValidatorBase(fieldName, isOptional, isNullable)
  , minValue_(minValue)
  , maxValue_(maxValue)
{
}

template<typename T>
inline std::optional<std::string> DoubleFieldValidator<T>::validate(const IDataReader& adapter) const noexcept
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
    std::optional<double> value;
    if (const auto err = adapter.getF64Field(fieldName, value))
    {
      return err.value();
    }

    // Value should be present since field exists and is not null
    if (!value.has_value())
    {
      return "Field '" + fieldName + "' could not be read";
    }

    T typedValue = static_cast<T>(value.value());

    if (minValue_ && typedValue < minValue_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' value " << typedValue << " is less than minimum required value " << minValue_.value();
      return oss.str();
    }

    if (maxValue_ && typedValue > maxValue_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' value " << typedValue << " exceeds maximum allowed value " << maxValue_.value();
      return oss.str();
    }

    return std::nullopt;
  }
  catch (const std::exception& e)
  {
    return std::string("Double validator threw exception: ") + e.what();
  }
  catch (...)
  {
    return std::string("Double validator threw unknown exception");
  }
}

template<typename T>
inline std::optional<std::string> DoubleFieldValidator<T>::validateValue(T value) const noexcept
{
  try
  {
    const std::string& fieldName = getFieldName();

    if (minValue_ && value < minValue_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' value " << value << " is less than minimum required value " << minValue_.value();
      return oss.str();
    }

    if (maxValue_ && value > maxValue_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' value " << value << " exceeds maximum allowed value " << maxValue_.value();
      return oss.str();
    }

    return std::nullopt;
  }
  catch (const std::exception& e)
  {
    return std::string("Double validator threw exception: ") + e.what();
  }
  catch (...)
  {
    return std::string("Double validator threw unknown exception");
  }
}

} // namespace boxpp
