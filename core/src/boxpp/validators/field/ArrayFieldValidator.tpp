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
std::optional<std::string> ArrayFieldValidator<ElementValidator>::validate(const DataReader& adapter) const noexcept
{
  const std::string& fieldName = getFieldName();

  if (const std::optional<std::string> error = adapter.hasField(fieldName))
  {
    if (isOptional())
    {
      return std::nullopt;
    }

    return *error;
  }

  if (const std::optional<std::string> notNullError = adapter.isNullField(fieldName); !notNullError)
  {
    if (isNullable())
    {
      return std::nullopt;
    }

    return "Field '" + fieldName + "' cannot be null";
  }

  if (const std::optional<std::string> error = adapter.isArrayField(fieldName))
  {
    return *error;
  }

  std::uint64_t length = 0;
  if (const std::optional<std::string> error = adapter.getArrayFieldSize(fieldName, length))
  {
    return *error;
  }

  if (minLength_ && length < *minLength_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' length " << length << " is less than minimum required length " << *minLength_;
    return message.str();
  }

  if (maxLength_ && length > *maxLength_)
  {
    std::ostringstream message;
    message << "Field '" << fieldName << "' length " << length << " exceeds maximum allowed length " << *maxLength_;
    return message.str();
  }

  for (std::uint64_t i = 0; i < length; ++i)
  {
    if (!detail::ElementValidatorInvoker<ElementValidator>::validate(adapter, fieldName, i))
    {
      std::ostringstream message;
      message << "Element " << i << " of field '" << fieldName << "' has unexpected type";
      return message.str();
    }
  }

  return std::nullopt;
}

} // namespace boxpp
