#pragma once

namespace boxpp
{

template<typename NestedValidator>
NestedObjectFieldValidator<NestedValidator>::NestedObjectFieldValidator(const std::string& fieldName, bool isOptional, bool isNullable) noexcept
  : FieldValidatorBase(fieldName, isOptional, isNullable)
{
}

template<typename NestedValidator>
std::optional<std::string> NestedObjectFieldValidator<NestedValidator>::validate(const DataReader& reader) const noexcept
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
  const std::optional<std::string> typeError = reader.isNestedObjectField(fieldName_);
  if (typeError.has_value())
  {
    return "Field '" + fieldName_ + "': " + *typeError;
  }

  // Get the nested reader and validate
  const std::unique_ptr<DataReader> nestedReader = reader.getNestedObjectField(fieldName_);
  if (!nestedReader)
  {
    return "Field '" + fieldName_ + "' could not be read as nested object";
  }

  // Validate nested object using the inner validator
  const NestedValidator innerValidator{};
  const std::optional<std::string> innerError = innerValidator.validate(*nestedReader);
  if (innerError.has_value())
  {
    return "Field '" + fieldName_ + "': " + *innerError;
  }

  return std::nullopt;
}

} // namespace boxpp
