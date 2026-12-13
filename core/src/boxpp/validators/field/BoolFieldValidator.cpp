#include <exception>

#include <boxpp/validators/field/BoolFieldValidator.hpp>

namespace boxpp
{

BoolFieldValidator::BoolFieldValidator(const std::string& fieldName, const bool isOptional, const bool isNullable) noexcept
  : FieldValidatorBase(fieldName, isOptional, isNullable)
{
}

std::optional<std::string> BoolFieldValidator::validate(const IDataReader& adapter) const noexcept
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
    return "Field '" + fieldName + "' is missing from JSON object";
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
  std::optional<bool> value;
  if (const auto err = adapter.getBoolField(fieldName, value))
  {
    return "Field '" + fieldName + "' is not a boolean: " + *err;
  }

  return std::nullopt;
}

std::optional<std::string> BoolFieldValidator::validateValue(const bool /*value*/) const noexcept
{
  return std::nullopt;
}

} // namespace boxpp
