#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>

#include <type_traits>

namespace boxpp
{

// Validator for nested object fields.
// Template parameter ObjectValidator must be a type with:
//   - Default constructor (may be private if this class is friended)
//   - std::optional<std::string> validate(const IDataReader&) const
template<typename ObjectValidator>
class NestedObjectFieldValidator : public FieldValidatorBase
{
public:
  explicit NestedObjectFieldValidator(const std::string& fieldName, bool isOptional = false, bool isNullable = false) noexcept
    : FieldValidatorBase(fieldName, isOptional, isNullable)
  {
  }

  std::optional<std::string> validate(const IDataReader& reader) const noexcept override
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
};

} // namespace boxpp
