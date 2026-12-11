#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>

namespace boxpp
{

// JsonFieldValidator validates that a field contains a string value
// which is syntactically valid JSON. It does not enforce any
// particular JSON shape or schema.
class JsonFieldValidator : public FieldValidatorBase
{
public:
  explicit JsonFieldValidator(const std::string& fieldName, bool isOptional = false, bool isNullable = false) noexcept;

  // Validate from a reader (used during createFromReader path)
  std::optional<std::string> validate(const IDataReader& adapter) const noexcept;

  // Validate from a raw string value (used during createImpl path)
  std::optional<std::string> validateValue(const std::string& value) const noexcept;
};

} // namespace boxpp
