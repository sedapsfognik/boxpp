#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>

#include <type_traits>

namespace boxpp
{

namespace detail
{

static constexpr const char* kArrayElementFieldName = "value";

// Helper that adapts different element validator types to a common
// interface for ArrayFieldValidator:
//
// 1) Trait-style validators with
//      static bool validate(const IDataReader&, const std::string&, std::uint64_t);
//    (e.g., AnyElementValidator, ElementValidator<ScalarValidator>).
// 2) Scalar field validators used directly as element validators, such as
//    StringFieldValidator, IntegerFieldValidator<>, BoolFieldValidator,
//    DoubleFieldValidator<>. These are detected as types that:
//      - expose validate(const IDataReader&) const, and
//      - are constructible from a single std::string field name.
//    For these, each array element is validated via a synthetic field
//    name detail::kArrayElementFieldName ("value") on the element reader.
// 3) Object validators with
//      std::optional<std::string> validate(const IDataReader&) const;
//    (e.g., generated AddressValidator). These are default-constructible
//    and are applied directly to each element reader.

template<typename, typename = void>
struct has_trait_style_validate : std::false_type
{
};

template<typename T>
struct has_trait_style_validate<
  T,
  std::void_t<decltype(T::validate(std::declval<const IDataReader&>(), std::declval<const std::string&>(), std::declval<std::uint64_t>()))>> : std::true_type
{
};

template<typename, typename = void>
struct has_object_style_validate : std::false_type
{
};

// Instance method: validator.validate(reader)
template<typename T>
struct has_object_style_validate<T, std::void_t<decltype(std::declval<const T&>().validate(std::declval<const IDataReader&>()))>> : std::true_type
{
};

template<typename T>
struct has_string_ctor : std::bool_constant<std::is_constructible_v<T, std::string>>
{
};

template<typename T>
struct ElementValidatorInvoker
{
  static bool validate(const IDataReader& adapter, const std::string& fieldName, std::uint64_t index) noexcept
  {
    if constexpr (has_trait_style_validate<T>::value)
    {
      // Trait-style element validator (e.g., AnyElementValidator or
      // ElementValidator<ScalarValidator>).
      return T::validate(adapter, fieldName, index);
    }
    else if constexpr (has_object_style_validate<T>::value && has_string_ctor<T>::value)
    {
      // Scalar field validator used directly as element validator. We
      // validate each element via a synthetic field named
      // detail::kArrayElementFieldName on the element reader.
      try
      {
        const auto elementReader = adapter.getArrayFieldElement(fieldName, index);
        if (!elementReader)
        {
          return false;
        }
        const T validator(detail::kArrayElementFieldName);
        const auto error = validator.validate(*elementReader);
        return !error.has_value();
      }
      catch (...)
      {
        return false;
      }
    }
    else if constexpr (has_object_style_validate<T>::value)
    {
      // Object validator (e.g., generated AddressValidator) applied to
      // each element reader directly.
      try
      {
        const auto elementReader = adapter.getArrayFieldElement(fieldName, index);
        if (!elementReader)
        {
          return false;
        }
        const T validator{};
        const auto error = validator.validate(*elementReader);
        return !error.has_value();
      }
      catch (...)
      {
        return false;
      }
    }
    else
    {
      // Unsupported element validator type.
      return false;
    }
  }
};

} // namespace detail

// Element validator concept used by ArrayFieldValidator.
// Each ElementValidator must provide:
//   static bool validate(const IDataReader& adapter,
//                        const std::string& fieldName,
//                        std::uint64_t index) noexcept;

// Shape-only element validator: accepts any element type.
struct AnyElementValidator
{
  static bool validate(const IDataReader&, const std::string&, std::uint64_t) noexcept
  {
    return true;
  }
};

// Generic adapter that reuses an existing scalar field validator type
// (e.g., StringFieldValidator, IntegerFieldValidator<int64_t>,
// BoolFieldValidator, DoubleFieldValidator<double>) to validate each array
// element via a fixed pseudo field name.
template<typename ScalarValidator>
struct ElementValidator
{
  static bool validate(const IDataReader& adapter, const std::string& fieldName, std::uint64_t index) noexcept
  {
    try
    {
      const auto elementReader = adapter.getArrayFieldElement(fieldName, index);
      if (!elementReader)
      {
        return false;
      }
      const ScalarValidator validator(detail::kArrayElementFieldName);
      const auto error = validator.validate(*elementReader);
      return !error.has_value();
    }
    catch (...)
    {
      return false;
    }
  }
};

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
                               bool isNullable                        = false)
    : FieldValidatorBase(fieldName, isOptional, isNullable)
    , minLength_(minLength)
    , maxLength_(maxLength)
  {
  }

  std::optional<std::string> validate(const IDataReader& adapter) const noexcept
  {
    try
    {
      const std::string& fieldName = getFieldName();

      if (const auto err = adapter.hasField(fieldName))
      {
        if (isOptional())
        {
          return std::nullopt;
        }
        return err.value();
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
        return err.value();
      }

      std::uint64_t length = 0;
      if (const auto err = adapter.getArrayFieldSize(fieldName, length))
      {
        return err.value();
      }

      if (minLength_ && length < minLength_.value())
      {
        std::ostringstream oss;
        oss << "Field '" << fieldName << "' length " << length << " is less than minimum required length " << minLength_.value();
        return oss.str();
      }

      if (maxLength_ && length > maxLength_.value())
      {
        std::ostringstream oss;
        oss << "Field '" << fieldName << "' length " << length << " exceeds maximum allowed length " << maxLength_.value();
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
    catch (const std::exception& e)
    {
      return std::string("Array validator threw exception: ") + e.what();
    }
    catch (...)
    {
      return std::string("Array validator threw unknown exception");
    }
  }
};

} // namespace boxpp
