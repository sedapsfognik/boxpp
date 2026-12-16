#include <cmath>
#include <sstream>

#include <boxpp/validators/field/DoubleFieldValidator.hpp>

namespace boxpp
{

template<typename T>
DoubleFieldValidator<T>::DoubleFieldValidator(
  const std::string& fieldName, std::optional<T> minValue, std::optional<T> maxValue, bool isOptional, bool isNullable) noexcept
  : FieldValidatorBase(fieldName, isOptional, isNullable)
  , minValue_(minValue)
  , maxValue_(maxValue)
{
}

template<typename T>
std::optional<std::string> DoubleFieldValidator<T>::validate(const DataReader& adapter) const noexcept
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
  std::optional<double> value;
  if (const std::optional<std::string> error = adapter.getF64Field(fieldName, value))
  {
    return *error;
  }

  // Value should be present since field exists and is not null
  if (!value.has_value())
  {
    return "Field '" + fieldName + "' could not be read";
  }

  if (std::isnan(*value))
  {
    return "Field '" + fieldName + "' is not a number (NaN)";
  }

  const T typedValue = static_cast<T>(*value);

  if (minValue_ && typedValue < *minValue_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' value " << typedValue << " is less than minimum required value " << *minValue_;
    return message.str();
  }

  if (maxValue_ && typedValue > *maxValue_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' value " << typedValue << " exceeds maximum allowed value " << *maxValue_;
    return message.str();
  }

  return std::nullopt;
}

template<typename T>
std::optional<std::string> DoubleFieldValidator<T>::validateValue(T value) const noexcept
{
  const std::string& fieldName = getFieldName();

  // NaN equals nothing and orders against nothing, so a model holding one couldn't be compared
  // or key a std::map: no field takes it.
  if (std::isnan(value))
  {
    return "Field '" + fieldName + "' is not a number (NaN)";
  }

  if (minValue_ && value < *minValue_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' value " << value << " is less than minimum required value " << *minValue_;
    return message.str();
  }

  if (maxValue_ && value > *maxValue_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' value " << value << " exceeds maximum allowed value " << *maxValue_;
    return message.str();
  }

  return std::nullopt;
}

// The two floating-point widths a model field has.
template class DoubleFieldValidator<float>;
template class DoubleFieldValidator<double>;

} // namespace boxpp
