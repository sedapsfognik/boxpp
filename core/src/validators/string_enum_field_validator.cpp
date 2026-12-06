#include <algorithm>
#include <cctype>
#include <exception>
#include <sstream>

#include <boxpp/validators/field/string_enum_field_validator.hpp>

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

std::optional<std::string> StringEnumFieldValidator::validate(const IDataReader& adapter) const noexcept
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
      std::string msg = "Field '" + fieldName + "' is missing from JSON object";
      if (!example_.empty())
      {
        msg += ". Example: \"" + example_ + "\"";
      }
      return msg;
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
    std::optional<std::string> value;
    if (const auto err = adapter.getStringField(fieldName, value))
    {
      return "Field '" + fieldName + "' is not a string: " + err.value();
    }

    // Value should be present since field exists and is not null
    if (!value.has_value())
    {
      return "Field '" + fieldName + "' could not be read";
    }

    const std::string& v = value.value();
    if (isValueAllowed(v))
    {
      return std::nullopt;
    }

    std::stringstream ss;
    ss << "Field '" << fieldName << "' has invalid value '" << v << "'. Allowed values: ";
    bool first = true;
    for (const auto& allowed : allowedValues_)
    {
      if (!first)
      {
        ss << ", ";
      }
      ss << "'" << allowed << "'";
      first = false;
    }
    if (!example_.empty())
    {
      ss << ". Example: \"" << example_ << "\"";
    }

    return ss.str();
  }
  catch (const std::exception& e)
  {
    return std::string("Enum validator threw exception: ") + e.what();
  }
  catch (...)
  {
    return std::string("Enum validator threw unknown exception");
  }
}

std::optional<std::string> StringEnumFieldValidator::validateValue(const std::string& value) const noexcept
{
  try
  {
    const std::string& fieldName = getFieldName();

    if (isValueAllowed(value))
    {
      return std::nullopt;
    }

    std::stringstream ss;
    ss << "Field '" << fieldName << "' has invalid value '" << value << "'. Allowed values: ";
    bool first = true;
    for (const auto& allowed : allowedValues_)
    {
      if (!first)
      {
        ss << ", ";
      }
      ss << "'" << allowed << "'";
      first = false;
    }
    if (!example_.empty())
    {
      ss << ". Example: \"" << example_ << "\"";
    }

    return ss.str();
  }
  catch (const std::exception& e)
  {
    return std::string("Enum validator threw exception: ") + e.what();
  }
  catch (...)
  {
    return std::string("Enum validator threw unknown exception");
  }
}

bool StringEnumFieldValidator::isValueAllowed(const std::string& value) const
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

std::string StringEnumFieldValidator::normalize(const std::string& str) const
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
