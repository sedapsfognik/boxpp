#pragma once

#include <optional>
#include <string>
#include <vector>

#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/validators/field/FieldValidatorBase.hpp>

namespace boxpp
{

/// An integer field: present (unless optional), not null (unless nullable), within
/// [minValue, maxValue] and not one of `excluded`. T is one of the eight fixed-width integers
/// (instantiated in IntegerFieldValidator.cpp).
template<typename T>
class IntegerFieldValidator : public FieldValidatorBase
{
public:
  explicit IntegerFieldValidator(const std::string& fieldName,
                                 std::optional<T> minValue = std::nullopt,
                                 std::optional<T> maxValue = std::nullopt,
                                 bool isOptional           = false,
                                 bool isNullable           = false,
                                 std::vector<T> excluded   = {}) noexcept;

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept;
  std::optional<std::string> validateValue(T value) const noexcept;

private:
  std::optional<T> minValue_;
  std::optional<T> maxValue_;
  std::vector<T> excluded_; // spec `except: [...]`: values the range allows but the field doesn't
};

} // namespace boxpp
