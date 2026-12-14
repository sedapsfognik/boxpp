#pragma once

#include <optional>

#include <type_traits>

namespace boxpp
{

/// The enum value with the number `value`, or nullopt when the enum has none: declared here,
/// specialised for each enum in its generated header. IntegerEnumFieldValidator validates
/// through it.
template<typename T>
std::optional<T> fromInt(std::underlying_type_t<T> value) noexcept;

} // namespace boxpp
