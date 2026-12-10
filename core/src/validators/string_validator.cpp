#include <cstdint>
#include <exception>
#include <sstream>

#include <boxpp/validators/field/string_validator.hpp>

#include <boost/regex.hpp>

namespace boxpp
{

namespace
{

// The value as quoted in an error message: at most 64 characters, so a huge
// rejected value does not become a huge error message (and log line).
std::string quoteValue(const std::string& v)
{
  constexpr std::uint64_t kMax = 64;
  if (v.size() <= kMax)
  {
    return "'" + v + "'";
  }
  return "'" + v.substr(0, kMax) + "...' (" + std::to_string(v.size()) + " characters)";
}

// regex_match that never throws: Boost.Regex reports a pattern whose matching
// would backtrack too much with an exception instead of hanging.
bool matches(const std::string& v, const boost::regex& re, bool& failed) noexcept
{
  try
  {
    failed = false;
    return boost::regex_match(v, re);
  }
  catch (...)
  {
    failed = true;
    return false;
  }
}

} // namespace

struct StringFieldValidator::CompiledPattern
{
  boost::regex regex;
};

StringFieldValidator::~StringFieldValidator()                                         = default;
StringFieldValidator::StringFieldValidator(StringFieldValidator&&) noexcept            = default;
StringFieldValidator& StringFieldValidator::operator=(StringFieldValidator&&) noexcept = default;

StringFieldValidator::StringFieldValidator(const std::string& fieldName,
                                           std::optional<std::string> regexPattern,
                                           std::optional<std::uint64_t> minLength,
                                           std::optional<std::uint64_t> maxLength,
                                           std::optional<std::string> example,
                                           const bool isOptional,
                                           const bool isNullable)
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
    regex_   = std::make_unique<CompiledPattern>(CompiledPattern{boost::regex(regexPattern, boost::regex::ECMAScript)});
    pattern_ = regexPattern;
    return true;
  }
  catch (const boost::regex_error&)
  {
    return false;
  }
}

StringFieldValidator& StringFieldValidator::setMinLength(const std::uint64_t minLength)
{
  minLength_ = minLength;
  return *this;
}

StringFieldValidator& StringFieldValidator::setMaxLength(const std::uint64_t maxLength)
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
    if (const auto err = adapter.hasField(fieldName))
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
      bool boxppRegexFailed = false;
      if (!matches(v, regex_->regex, boxppRegexFailed))
      {
        std::ostringstream oss;
        if (boxppRegexFailed)
        {
          oss << "Field '" << fieldName << "' value could not be checked against pattern '" << pattern_.value() << "'";
          return oss.str();
        }
        oss << "Field '" << fieldName << "' value " << quoteValue(v) << " does not match pattern '" << pattern_.value() << "'";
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
      bool boxppRegexFailed = false;
      if (!matches(value, regex_->regex, boxppRegexFailed))
      {
        std::ostringstream oss;
        if (boxppRegexFailed)
        {
          oss << "Field '" << fieldName << "' value could not be checked against pattern '" << pattern_.value() << "'";
          return oss.str();
        }
        oss << "Field '" << fieldName << "' value " << quoteValue(value) << " does not match pattern '" << pattern_.value() << "'";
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
