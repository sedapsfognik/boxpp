#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/validators/field/FieldValidatorBase.hpp>

namespace boxpp
{

/// An array field: present (unless optional), not null (unless nullable), an array, with a
/// length within [minLength, maxLength], and every element passing ElementValidator
/// (detail::ElementValidatorInvoker says how each kind of element validator is run).
template<typename ElementValidator>
class ArrayFieldValidator : public FieldValidatorBase
{
private:
  std::optional<std::uint64_t> minLength_;
  std::optional<std::uint64_t> maxLength_;

public:
  explicit ArrayFieldValidator(const std::string& fieldName,
                               std::optional<std::uint64_t> minLength = std::nullopt,
                               std::optional<std::uint64_t> maxLength = std::nullopt,
                               bool isOptional                        = false,
                               bool isNullable                        = false) noexcept;

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept;
};

} // namespace boxpp

#include "ArrayFieldValidator.tpp"
