#pragma once

#include <sstream>

#include <boxpp/validators/field/detail/ElementValidatorInvoker.hpp>

namespace boxpp
{

template<typename ElementValidator>
ArrayFieldValidator<ElementValidator>::ArrayFieldValidator(
  const std::string& fieldName, std::optional<std::uint64_t> minLength, std::optional<std::uint64_t> maxLength, bool isOptional, bool isNullable) noexcept
  : FieldValidatorBase(fieldName, isOptional, isNullable)
  , minLength_(minLength)
  , maxLength_(maxLength)
{
}

template<typename ElementValidator>
std::optional<std::string> ArrayFieldValidator<ElementValidator>::validate(const IDataReader& adapter) const noexcept
{
  const std::string& fieldName = getFieldName();

  if (const auto err = adapter.hasField(fieldName))
  {
    if (isOptional())
    {
      return std::nullopt;
    }
    return *err;
  }

  if (const auto nullErr = adapter.isNullField(fieldName); !nullErr)
  {
    if (isNullable())
    {
      return std::nullopt;
    }
    return "Field '" + fieldName + "' cannot be null";
  }

  if (const auto err = adapter.isArrayField(fieldName))
  {
    return *err;
  }

  std::uint64_t length = 0;
  if (const auto err = adapter.getArrayFieldSize(fieldName, length))
  {
    return *err;
  }

  if (minLength_ && length < *minLength_)
  {
    std::ostringstream oss;
    oss << "Field '" << fieldName << "' length " << length << " is less than minimum required length " << *minLength_;
    return oss.str();
  }

  if (maxLength_ && length > *maxLength_)
  {
    std::ostringstream oss;
    oss << "Field '" << fieldName << "' length " << length << " exceeds maximum allowed length " << *maxLength_;
    return oss.str();
  }

  for (std::uint64_t i = 0; i < length; ++i)
  {
    if (!detail::ElementValidatorInvoker<ElementValidator>::validate(adapter, fieldName, i))
    {
      std::ostringstream oss;
      oss << "Element " << i << " of field '" << fieldName << "' has unexpected type";
      return oss.str();
    }
  }

  return std::nullopt;
}

} // namespace boxpp
