#include <algorithm>
#include <cctype>
#include <exception>
#include <sstream>

#include <boxpp/validators/field/StringEnumFieldValidator.hpp>

namespace boxpp
{

StringEnumFieldValidator::StringEnumFieldValidator(const std::string& fieldName,
                                                   const std::vector<std::string>& allowedValues,
                                                   const bool caseSensitive,
                                                   const std::string& example,
                                                   const bool isOptional,
                                                   const bool isNullable)
  : FieldValidatorBase(fieldName, isOptional, isNullable)
  , allowedValues_(allowedValues.begin(), allowedValues.end())
  , caseSensitive_(caseSensitive)
  , example_(example)
{
}

std::optional<std::string> StringEnumFieldValidator::validate(const DataReader& adapter) const noexcept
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

    std::string message = "Field '" + fieldName + "' is missing from JSON object";
    if (!example_.empty())
    {
      message += ". Example: \"" + example_ + "\"";
    }

    return message;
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
  std::optional<std::string> value;
  if (const std::optional<std::string> error = adapter.getStringField(fieldName, value))
  {
    return "Field '" + fieldName + "' is not a string: " + *error;
  }

  // Value should be present since field exists and is not null
  if (!value.has_value())
  {
    return "Field '" + fieldName + "' could not be read";
  }

  const std::string& v = *value;
  if (isValueAllowed(v))
  {
    return std::nullopt;
  }

  std::stringstream message;
  message << "Field '" << fieldName << "' has invalid value '" << v << "'. Allowed values: ";
  bool first = true;
  for (const auto& allowed : allowedValues_)
  {
    if (!first)
    {
      message << ", ";
    }

    message << "'" << allowed << "'";
    first = false;
  }

  if (!example_.empty())
  {
    message << ". Example: \"" << example_ << "\"";
  }

  return message.str();
}

std::optional<std::string> StringEnumFieldValidator::validateValue(const std::string& value) const noexcept
{
  const std::string& fieldName = getFieldName();

  if (isValueAllowed(value))
  {
    return std::nullopt;
  }

  std::stringstream message;
  message << "Field '" << fieldName << "' has invalid value '" << value << "'. Allowed values: ";
  bool first = true;
  for (const auto& allowed : allowedValues_)
  {
    if (!first)
    {
      message << ", ";
    }

    message << "'" << allowed << "'";
    first = false;
  }

  if (!example_.empty())
  {
    message << ". Example: \"" << example_ << "\"";
  }

  return message.str();
}

bool StringEnumFieldValidator::isValueAllowed(const std::string& value) const noexcept
{
  if (caseSensitive_)
  {
    return allowedValues_.find(value) != allowedValues_.end();
  }
  else
  {
    const std::string normalizedValue = normalize(value);
    for (const auto& allowed : allowedValues_)
    {
      if (normalizedValue == normalize(allowed))
      {
        return true;
      }
    }

    return false;
  }
}

std::string StringEnumFieldValidator::normalize(const std::string& str) const noexcept
{
  std::string result = str;
  std::transform(result.begin(),
                 result.end(),
                 result.begin(),
                 [](unsigned char c)
                 {
                   return std::tolower(c);
                 });

  return result;
}

} // namespace boxpp
