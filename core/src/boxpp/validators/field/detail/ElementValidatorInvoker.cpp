#include <memory>
#include <optional>

#include <boxpp/validators/field/detail/ElementValidatorInvoker.hpp>

namespace boxpp::detail
{

namespace
{

// The name a scalar element is read by from its element reader: every reader's array
// element is a model with this one field.
const std::string kElementFieldName = "value";

// Element `index` of the array `fieldName`, checked by `validator` as the element's one field.
bool validateScalarElement(const IFieldValidator& validator, const IDataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  const std::unique_ptr<IDataReader> elementReader = reader.getArrayFieldElement(fieldName, index);
  if (!elementReader)
  {
    return false;
  }
  const std::optional<std::string> error = validator.validate(*elementReader);
  return !error.has_value();
}

} // namespace

template<>
bool ElementValidatorInvoker<AnyElementValidator>::validate(const IDataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  return AnyElementValidator::validate(reader, fieldName, index);
}

template<>
bool ElementValidatorInvoker<StringFieldValidator>::validate(const IDataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  return validateScalarElement(StringFieldValidator(kElementFieldName), reader, fieldName, index);
}

template<>
bool ElementValidatorInvoker<IntegerFieldValidator<std::int64_t>>::validate(const IDataReader& reader,
                                                                            const std::string& fieldName,
                                                                            const std::uint64_t index) noexcept
{
  return validateScalarElement(IntegerFieldValidator<std::int64_t>(kElementFieldName), reader, fieldName, index);
}

template<>
bool ElementValidatorInvoker<BoolFieldValidator>::validate(const IDataReader& reader, const std::string& fieldName, const std::uint64_t index) noexcept
{
  return validateScalarElement(BoolFieldValidator(kElementFieldName), reader, fieldName, index);
}

template<>
bool ElementValidatorInvoker<DoubleFieldValidator<double>>::validate(const IDataReader& reader,
                                                                     const std::string& fieldName,
                                                                     const std::uint64_t index) noexcept
{
  return validateScalarElement(DoubleFieldValidator<double>(kElementFieldName), reader, fieldName, index);
}

} // namespace boxpp::detail
