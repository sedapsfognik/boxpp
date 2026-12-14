#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/validators/field/FieldValidatorBase.hpp>

namespace boxpp
{

class StringFieldValidator : public FieldValidatorBase
{
public:
  explicit StringFieldValidator(const std::string& fieldName,
                                std::optional<std::string> regexPattern = std::nullopt,
                                std::optional<std::uint64_t> minLength  = std::nullopt,
                                std::optional<std::uint64_t> maxLength  = std::nullopt,
                                std::optional<std::string> example      = std::nullopt,
                                bool isOptional                         = false,
                                bool isNullable                         = false) noexcept;

  ~StringFieldValidator() noexcept;
  StringFieldValidator(StringFieldValidator&&) noexcept;
  StringFieldValidator& operator=(StringFieldValidator&&) noexcept;

  bool setPattern(const std::string& regexPattern) noexcept;
  StringFieldValidator& setMinLength(std::uint64_t minLength) noexcept;
  StringFieldValidator& setMaxLength(std::uint64_t maxLength) noexcept;

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept;
  std::optional<std::string> validateValue(const std::string& value) const noexcept;

private:
  // The compiled pattern (StringFieldValidator.cpp). Boost.Regex, not std::regex:
  // libstdc++'s std::regex recurses per matched character and overflows the
  // stack on long input (a ~100 KB value crashed the process). Boost.Regex
  // matches without recursion, with the same ECMAScript syntax (lookaheads
  // included).
  struct CompiledPattern;

  std::optional<std::string> pattern_;
  std::unique_ptr<CompiledPattern> regex_;
  std::optional<std::uint64_t> minLength_;
  std::optional<std::uint64_t> maxLength_;
  std::optional<std::string> example_;
};

} // namespace boxpp
