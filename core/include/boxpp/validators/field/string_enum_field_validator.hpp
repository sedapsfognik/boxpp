#pragma once

#include <optional>
#include <set>
#include <string>
#include <vector>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>

namespace boxpp
{

class StringEnumFieldValidator : public FieldValidatorBase
{
public:
  StringEnumFieldValidator(const std::string& fieldName,
                           const std::vector<std::string>& allowedValues,
                           bool caseSensitive         = true,
                           const std::string& example = "",
                           bool isOptional            = false,
                           bool isNullable            = false);

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept;
  std::optional<std::string> validateValue(const std::string& value) const noexcept;

private:
  std::set<std::string> allowedValues_;
  bool caseSensitive_;
  std::string example_;

  bool isValueAllowed(const std::string& value) const noexcept;
  std::string normalize(const std::string& str) const noexcept;
};

} // namespace boxpp
