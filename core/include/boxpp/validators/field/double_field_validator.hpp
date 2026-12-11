#pragma once

#include <limits>
#include <optional>
#include <string>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>

namespace boxpp
{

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

#include "double_field_validator_impl.hpp"
