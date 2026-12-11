#pragma once

#include <string>

#include <boxpp/validators/field_validator.hpp>

namespace boxpp
{

class FieldValidatorBase : public IFieldValidator
{
protected:
  std::string fieldName_;
  bool isOptional_ = false;
  bool isNullable_ = false;

public:
  FieldValidatorBase(const std::string& fieldName, bool isOptional = false, bool isNullable = false) noexcept;

  const std::string& getFieldName() const noexcept override;
  bool isOptional() const noexcept override;
  bool isNullable() const noexcept override;
};

} // namespace boxpp
