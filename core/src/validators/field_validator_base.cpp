#include <boxpp/validators/field/field_validator_base.hpp>

namespace boxpp
{

FieldValidatorBase::FieldValidatorBase(const std::string& fieldName, const bool isOptional, const bool isNullable) noexcept
  : fieldName_(fieldName)
  , isOptional_(isOptional)
  , isNullable_(isNullable)
{
}

const std::string& FieldValidatorBase::getFieldName() const noexcept
{
  return fieldName_;
}

bool FieldValidatorBase::isOptional() const noexcept
{
  return isOptional_;
}

bool FieldValidatorBase::isNullable() const noexcept
{
  return isNullable_;
}

} // namespace boxpp
