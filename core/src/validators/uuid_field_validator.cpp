#include <boxpp/validators/field/uuid_field_validator.hpp>

namespace boxpp
{

UuidFieldValidator::UuidFieldValidator(const std::string& fieldName, bool isOptional, bool isNullable) : FieldValidatorBase(fieldName, isOptional, isNullable)
{
}

const std::regex& UuidFieldValidator::getUuidRegex()
{
  // RFC 4122 standard format: 8-4-4-4-12 with hyphens (case insensitive)
  static const std::regex uuidRegex(
    "[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{"
    "4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}",
    std::regex::icase);
  return uuidRegex;
}

std::optional<std::string> UuidFieldValidator::validate(const IDataReader& adapter) const noexcept
{
  // First check if field is present
  if (auto err = adapter.hasField(fieldName_))
  {
    // Field missing
    if (isOptional_)
    {
      return std::nullopt;
    }
    return "Field '" + fieldName_ + "' is required but missing";
  }

  // Check if field is null (must check before getting value)
  if (auto nullErr = adapter.isNullField(fieldName_); !nullErr)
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
  if (auto err = adapter.getStringField(fieldName_, value))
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

  try
  {
    if (!std::regex_match(v, getUuidRegex()))
    {
      return "Field '" + fieldName_ +
             "' must be a valid UUID (format: "
             "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx)";
    }
  }
  catch (const std::regex_error&)
  {
    return "Field '" + fieldName_ + "' UUID validation error";
  }

  return std::nullopt;
}

} // namespace boxpp
