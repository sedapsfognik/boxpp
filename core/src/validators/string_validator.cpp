#include <exception>
#include <sstream>

#include <boxpp/validators/field/string_validator.hpp>

namespace boxpp
{

StringFieldValidator::StringFieldValidator(const std::string& fieldName,
                                           std::optional<std::string> regexPattern,
                                           std::optional<size_t> minLength,
                                           std::optional<size_t> maxLength,
                                           std::optional<std::string> example,
                                           bool isOptional,
                                           bool isNullable)
  : FieldValidatorBase(fieldName, isOptional, isNullable)
  , pattern_(std::nullopt)
  , regex_(nullptr)
  , minLength_(minLength)
  , maxLength_(maxLength)
  , example_(example)
{
  if (regexPattern)
  {
    setPattern(regexPattern.value());
  }
}

bool StringFieldValidator::setPattern(const std::string& regexPattern)
{
  try
  {
    regex_   = std::make_unique<std::regex>(regexPattern);
    pattern_ = regexPattern;
    return true;
  }
  catch (const std::regex_error& e)
  {
    return false;
  }
}

StringFieldValidator& StringFieldValidator::setMinLength(size_t minLength)
{
  minLength_ = minLength;
  return *this;
}

StringFieldValidator& StringFieldValidator::setMaxLength(size_t maxLength)
{
  maxLength_ = maxLength;
  return *this;
}

std::optional<std::string> StringFieldValidator::validate(const IDataReader& adapter) const noexcept
{
  try
  {
    const std::string& fieldName = getFieldName();

    // First check if field is present
    if (auto err = adapter.hasField(fieldName))
    {
      // Field missing
      if (isOptional())
      {
        return std::nullopt;
      }
      std::string msg = "Field '" + fieldName + "' is missing from JSON object";
      if (example_)
      {
        msg += ". Example: \"" + example_.value() + "\"";
      }
      return msg;
    }

    // Check if field is null (must check before getting value)
    if (auto nullErr = adapter.isNullField(fieldName); !nullErr)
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
    if (auto err = adapter.getStringField(fieldName, value))
    {
      return "Field '" + fieldName + "' is not a string: " + err.value();
    }

    // Value should be present since field exists and is not null
    if (!value.has_value())
    {
      return "Field '" + fieldName + "' could not be read";
    }

    const std::string& v = value.value();

    if (minLength_ && v.length() < minLength_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' length " << v.length() << " is less than minimum required length " << minLength_.value();
      if (example_)
      {
        oss << ". Example: \"" << example_.value() << "\"";
      }
      return oss.str();
    }

    if (maxLength_ && v.length() > maxLength_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' length " << v.length() << " exceeds maximum allowed length " << maxLength_.value();
      if (example_)
      {
        oss << ". Example: \"" << example_.value() << "\"";
      }
      return oss.str();
    }

    if (pattern_ && regex_)
    {
      if (!std::regex_match(v, *regex_))
      {
        std::ostringstream oss;
        oss << "Field '" << fieldName << "' value '" << v << "' does not match pattern '" << pattern_.value() << "'";
        if (example_)
        {
          oss << ". Example: \"" << example_.value() << "\"";
        }
        return oss.str();
      }
    }

    return std::nullopt;
  }
  catch (const std::exception& e)
  {
    return std::string("String validator threw exception: ") + e.what();
  }
  catch (...)
  {
    return std::string("String validator threw unknown exception");
  }
}

std::optional<std::string> StringFieldValidator::validateValue(const std::string& value) const noexcept
{
  try
  {
    const std::string& fieldName = getFieldName();

    if (minLength_ && value.length() < minLength_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' length " << value.length() << " is less than minimum required length " << minLength_.value();
      if (example_)
      {
        oss << ". Example: \"" << example_.value() << "\"";
      }
      return oss.str();
    }

    if (maxLength_ && value.length() > maxLength_.value())
    {
      std::ostringstream oss;
      oss << "Field '" << fieldName << "' length " << value.length() << " exceeds maximum allowed length " << maxLength_.value();
      if (example_)
      {
        oss << ". Example: \"" << example_.value() << "\"";
      }
      return oss.str();
    }

    if (pattern_ && regex_)
    {
      if (!std::regex_match(value, *regex_))
      {
        std::ostringstream oss;
        oss << "Field '" << fieldName << "' value '" << value << "' does not match pattern '" << pattern_.value() << "'";
        if (example_)
        {
          oss << ". Example: \"" << example_.value() << "\"";
        }
        return oss.str();
      }
    }

    return std::nullopt;
  }
  catch (const std::exception& e)
  {
    return std::string("String validator threw exception: ") + e.what();
  }
  catch (...)
  {
    return std::string("String validator threw unknown exception");
  }
}

} // namespace boxpp
