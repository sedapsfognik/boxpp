#include <cstdint>
#include <exception>
#include <map>
#include <sstream>

#include <boost/regex.hpp>
#include <boxpp/CheckedAccess.hpp>
#include <boxpp/validators/field/StringFieldValidator.hpp>

namespace boxpp
{

namespace
{

// The value as quoted in an error message: at most 64 characters, so a huge
// rejected value does not become a huge error message (and log line).
std::string quoteValue(const std::string& value) noexcept
{
  constexpr std::uint64_t kMaxQuoted = 64;
  if (value.size() <= kMaxQuoted)
  {
    return "'" + value + "'";
  }

  return "'" + std::string(slice(value, 0, kMaxQuoted)) + "...' (" + std::to_string(value.size()) + " characters)";
}

// regex_match that never throws: Boost.Regex reports a pattern whose matching
// would backtrack too much with an exception instead of hanging.
bool matches(const std::string& value, const boost::regex& pattern, bool& failed) noexcept
{
  failed = false;
  try // nothrow: Boost.Regex
  {
    return boost::regex_match(value, pattern);
  }
  catch (const std::exception&)
  {
    failed = true;
    return false;
  }
}

// The pattern compiled, from this thread's cache, compiling it the first time; null when it
// doesn't compile (which isn't cached). Per thread, so no lock: a server's threads are few and
// long-lived, and each compiles a pattern once.
std::shared_ptr<const boost::regex> compiledPattern(const std::string& regexPattern) noexcept
{
  thread_local std::map<std::string, std::shared_ptr<const boost::regex>> compiled;
  if (const auto found = compiled.find(regexPattern); found != compiled.end())
  {
    return found->second;
  }

  try // nothrow: Boost.Regex
  {
    const std::shared_ptr<const boost::regex> pattern = std::make_shared<const boost::regex>(regexPattern, boost::regex::ECMAScript);
    compiled.emplace(regexPattern, pattern);
    return pattern;
  }
  catch (const boost::regex_error&)
  {
    return nullptr;
  }
}

} // namespace

StringFieldValidator::StringFieldValidator(const std::string& fieldName,
                                           std::optional<std::string> regexPattern,
                                           std::optional<std::uint64_t> minLength,
                                           std::optional<std::uint64_t> maxLength,
                                           std::optional<std::string> example,
                                           const bool isOptional,
                                           const bool isNullable) noexcept
  : FieldValidatorBase(fieldName, isOptional, isNullable)
  , pattern_(std::nullopt)
  , regex_(nullptr)
  , minLength_(minLength)
  , maxLength_(maxLength)
  , example_(example)
{
  if (regexPattern)
  {
    setPattern(*regexPattern);
  }
}

bool StringFieldValidator::setPattern(const std::string& regexPattern) noexcept
{
  std::shared_ptr<const boost::regex> compiled = compiledPattern(regexPattern);
  if (!compiled)
  {
    return false;
  }

  regex_   = std::move(compiled);
  pattern_ = regexPattern;
  return true;
}

StringFieldValidator& StringFieldValidator::setMinLength(const std::uint64_t minLength) noexcept
{
  minLength_ = minLength;
  return *this;
}

StringFieldValidator& StringFieldValidator::setMaxLength(const std::uint64_t maxLength) noexcept
{
  maxLength_ = maxLength;
  return *this;
}

std::optional<std::string> StringFieldValidator::validate(const DataReader& adapter) const noexcept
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
    if (example_)
    {
      message += ". Example: \"" + *example_ + "\"";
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

  if (minLength_ && v.length() < *minLength_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' length " << v.length() << " is less than minimum required length " << *minLength_;
    if (example_)
    {
      message << ". Example: \"" << *example_ << "\"";
    }

    return message.str();
  }

  if (maxLength_ && v.length() > *maxLength_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' length " << v.length() << " exceeds maximum allowed length " << *maxLength_;
    if (example_)
    {
      message << ". Example: \"" << *example_ << "\"";
    }

    return message.str();
  }

  if (pattern_ && regex_)
  {
    bool boxppRegexFailed = false;
    if (!matches(v, *regex_, boxppRegexFailed))
    {
      std::ostringstream message;
      if (boxppRegexFailed)
      {
        message << "Field '" << fieldName << "' value could not be checked against pattern '" << *pattern_ << "'";
        return message.str();
      }

      message << "Field '" << fieldName << "' value " << quoteValue(v) << " does not match pattern '" << *pattern_ << "'";
      if (example_)
      {
        message << ". Example: \"" << *example_ << "\"";
      }

      return message.str();
    }
  }

  return std::nullopt;
}

std::optional<std::string> StringFieldValidator::validateValue(const std::string& value) const noexcept
{
  const std::string& fieldName = getFieldName();

  if (minLength_ && value.length() < *minLength_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' length " << value.length() << " is less than minimum required length " << *minLength_;
    if (example_)
    {
      message << ". Example: \"" << *example_ << "\"";
    }

    return message.str();
  }

  if (maxLength_ && value.length() > *maxLength_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' length " << value.length() << " exceeds maximum allowed length " << *maxLength_;
    if (example_)
    {
      message << ". Example: \"" << *example_ << "\"";
    }

    return message.str();
  }

  if (pattern_ && regex_)
  {
    bool boxppRegexFailed = false;
    if (!matches(value, *regex_, boxppRegexFailed))
    {
      std::ostringstream message;
      if (boxppRegexFailed)
      {
        message << "Field '" << fieldName << "' value could not be checked against pattern '" << *pattern_ << "'";
        return message.str();
      }

      message << "Field '" << fieldName << "' value " << quoteValue(value) << " does not match pattern '" << *pattern_ << "'";
      if (example_)
      {
        message << ". Example: \"" << *example_ << "\"";
      }

      return message.str();
    }
  }

  return std::nullopt;
}

} // namespace boxpp
