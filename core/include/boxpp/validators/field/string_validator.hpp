#pragma once

#include <memory>
#include <optional>
#include <regex>
#include <string>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>

namespace boxpp
{

class StringFieldValidator : public FieldValidatorBase
{
private:
  std::optional<std::string> pattern_;
  std::unique_ptr<std::regex> regex_;
  std::optional<size_t> minLength_;
  std::optional<size_t> maxLength_;
  std::optional<std::string> example_;

public:
  explicit StringFieldValidator(const std::string& fieldName,
                                std::optional<std::string> regexPattern = std::nullopt,
                                std::optional<size_t> minLength         = std::nullopt,
                                std::optional<size_t> maxLength         = std::nullopt,
                                std::optional<std::string> example      = std::nullopt,
                                bool isOptional                         = false,
                                bool isNullable                         = false);

  bool setPattern(const std::string& regexPattern);
  StringFieldValidator& setMinLength(size_t minLength);
  StringFieldValidator& setMaxLength(size_t maxLength);

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept;
  std::optional<std::string> validateValue(const std::string& value) const noexcept;
};

} // namespace boxpp
