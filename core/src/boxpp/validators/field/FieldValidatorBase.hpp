#pragma once

#include <string>

#include <boxpp/validators/IFieldValidator.hpp>

namespace boxpp
{

class FieldValidatorBase : public IFieldValidator
{
public:
  FieldValidatorBase(const std::string& fieldName, bool isOptional = false, bool isNullable = false) noexcept;

  const std::string& getFieldName() const noexcept override;
  bool isOptional() const noexcept override;
  bool isNullable() const noexcept override;

protected:
  std::string fieldName_;
  bool isOptional_ = false;
  bool isNullable_ = false;
};

} // namespace boxpp
