#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/validators/field/IntegerFieldValidator.hpp>

namespace boxpp
{

namespace
{

// The field as the validator's integer type: one reader call per width.
std::optional<std::string> readInteger(const IDataReader& reader, const std::string& fieldName, std::optional<int8_t>& value) noexcept
{
  return reader.getInt8Field(fieldName, value);
}

std::optional<std::string> readInteger(const IDataReader& reader, const std::string& fieldName, std::optional<int16_t>& value) noexcept
{
  return reader.getInt16Field(fieldName, value);
}

std::optional<std::string> readInteger(const IDataReader& reader, const std::string& fieldName, std::optional<int32_t>& value) noexcept
{
  return reader.getInt32Field(fieldName, value);
}

std::optional<std::string> readInteger(const IDataReader& reader, const std::string& fieldName, std::optional<int64_t>& value) noexcept
{
  return reader.getInt64Field(fieldName, value);
}

std::optional<std::string> readInteger(const IDataReader& reader, const std::string& fieldName, std::optional<uint8_t>& value) noexcept
{
  return reader.getUInt8Field(fieldName, value);
}

std::optional<std::string> readInteger(const IDataReader& reader, const std::string& fieldName, std::optional<uint16_t>& value) noexcept
{
  return reader.getUInt16Field(fieldName, value);
}

std::optional<std::string> readInteger(const IDataReader& reader, const std::string& fieldName, std::optional<uint32_t>& value) noexcept
{
  return reader.getUInt32Field(fieldName, value);
}

std::optional<std::string> readInteger(const IDataReader& reader, const std::string& fieldName, std::optional<uint64_t>& value) noexcept
{
  return reader.getUInt64Field(fieldName, value);
}

} // namespace

template<typename T>
IntegerFieldValidator<T>::IntegerFieldValidator(
  const std::string& fieldName, std::optional<T> minValue, std::optional<T> maxValue, bool isOptional, bool isNullable, std::vector<T> excluded) noexcept
  : FieldValidatorBase(fieldName, isOptional, isNullable)
  , minValue_(minValue)
  , maxValue_(maxValue)
  , excluded_(std::move(excluded))
{
}

template<typename T>
std::optional<std::string> IntegerFieldValidator<T>::validate(const IDataReader& adapter) const noexcept
{
  const std::string& fieldName = getFieldName();

  // First check if field is present
  if (const std::optional<std::string> error = adapter.hasField(fieldName))
  {
    // Field missing
    if (isOptional())
    {
      return std::nullopt;
    }
    return "Field '" + fieldName + "' is missing";
  }

  // Check if field is null (must check before getting value)
  if (const std::optional<std::string> notNullError = adapter.isNullField(fieldName); !notNullError)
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
  if (const std::optional<std::string> error = readInteger(adapter, fieldName, value))
  {
    return "Field '" + fieldName + "' error: " + *error;
  }

  // Value should be present since field exists and is not null
  if (!value.has_value())
  {
    return "Field '" + fieldName + "' could not be read";
  }

  return validateValue(*value);
}

template<typename T>
std::optional<std::string> IntegerFieldValidator<T>::validateValue(T value) const noexcept
{
  const std::string& fieldName = getFieldName();

  // std::to_string, not a stream: an int8_t or uint8_t prints as a number, not a character.
  if (minValue_ && value < *minValue_)
  {
    return "Field '" + fieldName + "' value " + std::to_string(value) + " is less than minimum allowed value " + std::to_string(*minValue_);
  }

  if (maxValue_ && value > *maxValue_)
  {
    return "Field '" + fieldName + "' value " + std::to_string(value) + " is greater than maximum allowed value " + std::to_string(*maxValue_);
  }

  if (std::find(excluded_.begin(), excluded_.end(), value) != excluded_.end())
  {
    return "Field '" + fieldName + "' value " + std::to_string(value) + " is not allowed";
  }

  return std::nullopt;
}

// The eight fixed-width integers a model field has.
template class IntegerFieldValidator<int8_t>;
template class IntegerFieldValidator<int16_t>;
template class IntegerFieldValidator<int32_t>;
template class IntegerFieldValidator<int64_t>;
template class IntegerFieldValidator<uint8_t>;
template class IntegerFieldValidator<uint16_t>;
template class IntegerFieldValidator<uint32_t>;
template class IntegerFieldValidator<uint64_t>;

} // namespace boxpp
