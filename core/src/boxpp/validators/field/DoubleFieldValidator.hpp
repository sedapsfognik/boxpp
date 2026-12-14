#pragma once

#include <optional>
#include <string>

#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/validators/field/FieldValidatorBase.hpp>

namespace boxpp
{

/// A float or double field: present (unless optional), not null (unless nullable), not NaN,
/// within [minValue, maxValue]. T is float or double (instantiated in DoubleFieldValidator.cpp).
template<typename T>
class DoubleFieldValidator : public FieldValidatorBase
{
private:
  std::optional<T> minValue_;
  std::optional<T> maxValue_;

public:
  explicit DoubleFieldValidator(const std::string& fieldName,
                                std::optional<T> minValue = std::nullopt,
                                std::optional<T> maxValue = std::nullopt,
                                bool isOptional           = false,
                                bool isNullable           = false) noexcept;

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept;
  std::optional<std::string> validateValue(T value) const noexcept;
};

} // namespace boxpp
