#pragma once

namespace boxpp
{

template<typename ObjectValidator>
NestedObjectFieldValidator<ObjectValidator>::NestedObjectFieldValidator(const std::string& fieldName, bool isOptional, bool isNullable) noexcept
  : FieldValidatorBase(fieldName, isOptional, isNullable)
{
}

template<typename ObjectValidator>
std::optional<std::string> NestedObjectFieldValidator<ObjectValidator>::validate(const IDataReader& reader) const noexcept
{
  // Check if field exists (hasField returns error if NOT found)
  if (reader.hasField(fieldName_).has_value())
  {
    if (isOptional_)
    {
      return std::nullopt; // Missing optional field is valid
    }
    return "Missing required field: " + fieldName_;
  }

  // Check if field is null (isNullField returns nullopt if null, error if not
  // null)
  if (!reader.isNullField(fieldName_).has_value())
  {
    if (isNullable_)
    {
      return std::nullopt; // Null nullable field is valid
    }
    return "Field '" + fieldName_ + "' cannot be null";
  }

  // Check if it's a valid nested object
  const auto typeErr = reader.isNestedObjectField(fieldName_);
  if (typeErr.has_value())
  {
    return "Field '" + fieldName_ + "': " + *typeErr;
  }

  // Get the nested reader and validate
  const auto nestedReader = reader.getNestedObjectField(fieldName_);
  if (!nestedReader)
  {
    return "Field '" + fieldName_ + "' could not be read as nested object";
  }

  // Validate nested object using the inner validator
  const ObjectValidator innerValidator{};
  const auto innerError = innerValidator.validate(*nestedReader);
  if (innerError.has_value())
  {
    return "Field '" + fieldName_ + "': " + *innerError;
  }

  return std::nullopt;
}

} // namespace boxpp
