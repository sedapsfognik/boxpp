#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>

namespace boxpp
{

class BoolFieldValidator : public FieldValidatorBase
{
public:
  explicit BoolFieldValidator(const std::string& fieldName, bool isOptional = false, bool isNullable = false) noexcept;

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept;

  std::optional<std::string> validateValue([[maybe_unused]] bool value) const noexcept
  {
    return std::nullopt; // No constraints for bool values
  }
};

} // namespace boxpp
