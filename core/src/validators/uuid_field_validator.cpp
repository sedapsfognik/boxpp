#include <cstdint>

#include <boxpp/validators/field/uuid_field_validator.hpp>

namespace boxpp
{

UuidFieldValidator::UuidFieldValidator(const std::string& fieldName, const bool isOptional, const bool isNullable)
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
  for (std::uint64_t i = 0; i < s.size(); ++i)
  {
    const bool hyphen = (i == 8 || i == 13 || i == 18 || i == 23);
    if (hyphen ? s[i] != '-' : !isHex(s[i]))
    {
      return false;
    }
  }
  return true;
}

} // namespace

std::optional<std::string> UuidFieldValidator::validate(const IDataReader& adapter) const noexcept
{
  // First check if field is present
  if (const auto err = adapter.hasField(fieldName_))
  {
    // Field missing
    if (isOptional_)
    {
      return std::nullopt;
    }
    return "Field '" + fieldName_ + "' is required but missing";
  }

  // Check if field is null (must check before getting value)
  if (const auto nullErr = adapter.isNullField(fieldName_); !nullErr)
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
  if (const auto err = adapter.getStringField(fieldName_, value))
  {
    return "Field '" + fieldName_ + "' is not a string: " + err.value();
  }

  // Value should be present since field exists and is not null
  if (!value.has_value())
  {
    return "Field '" + fieldName_ + "' could not be read";
  }

  const std::string& v = value.value();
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
