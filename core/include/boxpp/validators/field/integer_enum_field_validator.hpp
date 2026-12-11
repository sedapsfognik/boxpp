#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <sstream>
#include <string>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>

#include <type_traits>

namespace boxpp
{

// Forward declaration for fromInt function (defined in generated enum headers)
template<typename T>
std::optional<T> fromInt(std::underlying_type_t<T> value);

template<typename EnumType>
class IntegerEnumFieldValidator : public FieldValidatorBase
{
public:
  IntegerEnumFieldValidator(const std::string& fieldName, bool isOptional = false, bool isNullable = false)
    : FieldValidatorBase(fieldName, isOptional, isNullable)
  {
    static_assert(std::is_enum_v<EnumType>, "EnumType must be an enum");
  }

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept
  {
    try
    {
      const std::string& fieldName = getFieldName();

      // First check if field is present
      if (const auto err = adapter.hasField(fieldName))
      {
        // Field missing
        if (isOptional())
        {
          return std::nullopt;
        }
        return "Field '" + fieldName + "' is missing";
      }

      // Check if field is null (must check before getting value)
      if (const auto nullErr = adapter.isNullField(fieldName); !nullErr)
      {
        // Field is null
        if (isNullable())
        {
          return std::nullopt;
        }
        return "Field '" + fieldName + "' cannot be null";
      }

      // Field is present and not null, get the value
      std::optional<int64_t> rawValue;
      if (const auto err = adapter.getInt64Field(fieldName, rawValue))
      {
        return err.value();
      }

      // Value should be present since field exists and is not null
      if (!rawValue.has_value())
      {
        return "Field '" + fieldName + "' could not be read";
      }

      // Check if value fits in underlying type
      using UnderlyingType = std::underlying_type_t<EnumType>;
      if (rawValue.value() < std::numeric_limits<UnderlyingType>::min() || rawValue.value() > std::numeric_limits<UnderlyingType>::max())
      {
        std::stringstream ss;
        ss << "Field '" << fieldName << "' value " << rawValue.value() << " is out of range for enum underlying type";
        return ss.str();
      }

      // Validate using fromInt template
      auto result = boxpp::fromInt<EnumType>(static_cast<UnderlyingType>(rawValue.value()));
      if (!result)
      {
        std::stringstream ss;
        ss << "Field '" << fieldName << "' has invalid enum value: " << rawValue.value();
        return ss.str();
      }

      return std::nullopt;
    }
    catch (const std::exception& e)
    {
      return std::string("Enum integer validator threw exception: ") + e.what();
    }
    catch (...)
    {
      return std::string("Enum integer validator threw unknown exception");
    }
  }

  std::optional<std::string> validateValue(EnumType value) const noexcept
  {
    try
    {
      const std::string& fieldName = getFieldName();
      using UnderlyingType         = std::underlying_type_t<EnumType>;

      // Validate using fromInt template (round-trip check)
      auto result = boxpp::fromInt<EnumType>(static_cast<UnderlyingType>(value));
      if (!result)
      {
        std::stringstream ss;
        // As a number: a std::uint8_t underlying type would stream as a character.
        if constexpr (std::is_signed_v<UnderlyingType>)
        {
          ss << "Field '" << fieldName << "' has invalid enum value: " << static_cast<std::int64_t>(value);
        }
        else
        {
          ss << "Field '" << fieldName << "' has invalid enum value: " << static_cast<std::uint64_t>(value);
        }
        return ss.str();
      }

      return std::nullopt;
    }
    catch (const std::exception& e)
    {
      return std::string("Enum integer validator threw exception: ") + e.what();
    }
    catch (...)
    {
      return std::string("Enum integer validator threw unknown exception");
    }
  }
};

} // namespace boxpp
