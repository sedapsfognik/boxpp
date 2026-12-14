#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/DataReader.hpp>
#include <boxpp/validators/field/FieldValidatorBase.hpp>

namespace boxpp
{

class BoolFieldValidator : public FieldValidatorBase
{
public:
  explicit BoolFieldValidator(const std::string& fieldName, bool isOptional = false, bool isNullable = false) noexcept;

  std::optional<std::string> validate(const DataReader& adapter) const noexcept;

  /// Always valid: a bool has no constraints.
  std::optional<std::string> validateValue(bool value) const noexcept;
};

} // namespace boxpp
