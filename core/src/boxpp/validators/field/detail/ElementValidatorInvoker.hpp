#pragma once

#include <cstdint>
#include <string>

#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/validators/field/AnyElementValidator.hpp>
#include <boxpp/validators/field/BoolFieldValidator.hpp>
#include <boxpp/validators/field/DoubleFieldValidator.hpp>
#include <boxpp/validators/field/IntegerFieldValidator.hpp>
#include <boxpp/validators/field/StringFieldValidator.hpp>

namespace boxpp::detail
{

/// How ArrayFieldValidator<ElementValidator> checks element `index` of the array `fieldName`:
///
/// - an object validator (a generated XxxValidator, by default): default-constructed and run
///   on the element's reader (ElementValidatorInvoker.tpp);
/// - a scalar field validator (StringFieldValidator, IntegerFieldValidator<std::int64_t>,
///   BoolFieldValidator, DoubleFieldValidator<double>): run on the element's reader as the
///   element's one field, "value" (adapters/detail/ArrayElementFieldName.hpp);
/// - AnyElementValidator: every element passes.
///
/// A generated validator befriends this struct, so its private default constructor is
/// reachable from here.
template<typename ElementValidator>
struct ElementValidatorInvoker
{
  /// Whether element `index` of the array `fieldName` of `reader` passes.
  static bool validate(const IDataReader& reader, const std::string& fieldName, std::uint64_t index) noexcept;
};

template<>
bool ElementValidatorInvoker<AnyElementValidator>::validate(const IDataReader& reader, const std::string& fieldName, std::uint64_t index) noexcept;
template<>
bool ElementValidatorInvoker<StringFieldValidator>::validate(const IDataReader& reader, const std::string& fieldName, std::uint64_t index) noexcept;
template<>
bool ElementValidatorInvoker<IntegerFieldValidator<std::int64_t>>::validate(const IDataReader& reader,
                                                                            const std::string& fieldName,
                                                                            std::uint64_t index) noexcept;
template<>
bool ElementValidatorInvoker<BoolFieldValidator>::validate(const IDataReader& reader, const std::string& fieldName, std::uint64_t index) noexcept;
template<>
bool ElementValidatorInvoker<DoubleFieldValidator<double>>::validate(const IDataReader& reader, const std::string& fieldName, std::uint64_t index) noexcept;

} // namespace boxpp::detail

#include "ElementValidatorInvoker.tpp"
