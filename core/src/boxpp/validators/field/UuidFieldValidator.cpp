#include <cstdint>

#include <boxpp/validators/field/UuidFieldValidator.hpp>

namespace boxpp
{

UuidFieldValidator::UuidFieldValidator(const std::string& fieldName, const bool isOptional, const bool isNullable) noexcept
  : FieldValidatorBase(fieldName, isOptional, isNullable)
{
}

namespace
{

bool isHex(const char c) noexcept
{
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// RFC 4122 text form: 8-4-4-4-12 hexadecimal digits with hyphens, any case.
bool isUuidText(const std::string& s) noexcept
{
  if (s.size() != 36)
  {
    return false;
  }

  std::uint64_t i = 0;
  for (const char c : s)
  {
    const bool hyphen = (i == 8 || i == 13 || i == 18 || i == 23);
    if (hyphen ? c != '-' : !isHex(c))
    {
      return false;
    }

    ++i;
  }

  return true;
}

} // namespace

std::optional<std::string> UuidFieldValidator::validate(const DataReader& adapter) const noexcept
{
  // First check if field is present
  if (const std::optional<std::string> error = adapter.hasField(fieldName_))
  {
    // Field missing
    if (isOptional_)
    {
      return std::nullopt;
    }

    return "Field '" + fieldName_ + "' is required but missing";
  }

  // Check if field is null (must check before getting value)
  if (const std::optional<std::string> notNullError = adapter.isNullField(fieldName_); !notNullError)
  {
    // Field is null
    if (isNullable_)
    {
      return std::nullopt;
    }

    return "Field '" + fieldName_ + "' cannot be null";
  }

  // Field is present and not null, get the value
  std::optional<std::string> value;
  if (const std::optional<std::string> error = adapter.getStringField(fieldName_, value))
  {
    return "Field '" + fieldName_ + "' is not a string: " + *error;
  }

  // Value should be present since field exists and is not null
  if (!value.has_value())
  {
    return "Field '" + fieldName_ + "' could not be read";
  }

  const std::string& v = *value;
  if (v.empty())
  {
    if (isNullable_)
    {
      return std::nullopt;
    }

    return "Field '" + fieldName_ + "' cannot be empty";
  }

  if (!isUuidText(v))
  {
    return "Field '" + fieldName_ +
           "' must be a valid UUID (format: "
           "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx)";
  }

  return std::nullopt;
}

} // namespace boxpp
