#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/validators/field/FieldValidatorBase.hpp>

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
  explicit NestedObjectFieldValidator(const std::string& fieldName, bool isOptional = false, bool isNullable = false) noexcept;

  std::optional<std::string> validate(const IDataReader& reader) const noexcept override;
};

} // namespace boxpp

#include "NestedObjectFieldValidator.tpp"
