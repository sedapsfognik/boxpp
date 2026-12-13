#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/validators/field/FieldValidatorBase.hpp>

namespace boxpp
{

/// An enum field sent as its number: present (unless optional), not null (unless nullable),
/// and a value the enum has (boxpp::fromInt). EnumType is a generated enum.
template<typename EnumType>
class IntegerEnumFieldValidator : public FieldValidatorBase
{
public:
  IntegerEnumFieldValidator(const std::string& fieldName, bool isOptional = false, bool isNullable = false) noexcept;

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept;

  std::optional<std::string> validateValue(EnumType value) const noexcept;
};

} // namespace boxpp

#include "IntegerEnumFieldValidator.tpp"
