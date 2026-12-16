#include <memory>
#include <optional>

#include <boxpp/adapters/detail/ArrayElementFieldName.hpp>
#include <boxpp/validators/field/detail/ElementValidatorInvoker.hpp>

namespace boxpp::detail
{

namespace
{

// Element `index` of the array `fieldName`, checked by `validator` as the element's one field.
bool validateScalarElement(const FieldValidator& validator, const DataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  const std::unique_ptr<DataReader> elementReader = reader.getArrayFieldElement(fieldName, index);
  if (!elementReader)
  {
    return false;
  }

  const std::optional<std::string> error = validator.validate(*elementReader);
  return !error.has_value();
}

} // namespace

template<>
bool ElementValidatorInvoker<AnyElementValidator>::validate(const DataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  return AnyElementValidator::validate(reader, fieldName, index);
}

template<>
bool ElementValidatorInvoker<StringFieldValidator>::validate(const DataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  return validateScalarElement(StringFieldValidator(arrayElementFieldName()), reader, fieldName, index);
}

template<>
bool ElementValidatorInvoker<IntegerFieldValidator<std::int64_t>>::validate(const DataReader& reader,
                                                                            const std::string& fieldName,
                                                                            const std::uint64_t index) noexcept
{
  return validateScalarElement(IntegerFieldValidator<std::int64_t>(arrayElementFieldName()), reader, fieldName, index);
}

template<>
bool ElementValidatorInvoker<BoolFieldValidator>::validate(const DataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  return validateScalarElement(BoolFieldValidator(arrayElementFieldName()), reader, fieldName, index);
}

template<>
bool ElementValidatorInvoker<DoubleFieldValidator<double>>::validate(const DataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  return validateScalarElement(DoubleFieldValidator<double>(arrayElementFieldName()), reader, fieldName, index);
}

} // namespace boxpp::detail
