#pragma once

#include <cstdint>
#include <string>

#include <boxpp/adapters/DataReader.hpp>

namespace boxpp
{

/// The element validator of an array whose elements aren't checked (only the array's shape
/// and length are): ArrayFieldValidator<AnyElementValidator>.
struct AnyElementValidator
{
  /// Always true: any element is accepted.
  static bool validate(const DataReader& reader, const std::string& fieldName, std::uint64_t index) noexcept;
};

} // namespace boxpp
