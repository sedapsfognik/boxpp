#pragma once

#include <optional>
#include <vector>

#include <string_view>
#include <type_traits>

namespace boxpp
{

// The conversions every generated enum has, from a name or a number to the enum and the list of
// its values. Only declared here: each enum's generated <Enum>Conversions.hpp declares its
// specializations, and its <Enum>Conversions.cpp defines them.

/// The value `text` names (its name in the spec, or one of its string aliases), or std::nullopt.
template<typename Enum>
std::optional<Enum> fromString(std::string_view text) noexcept;

/// The value whose number is `value`, or std::nullopt: raw numbers become enums here.
template<typename Enum>
std::optional<Enum> fromInt(std::underlying_type_t<Enum> value) noexcept;

/// Every value, in the spec's order (seeding a catalog table, checking a switch covers them all).
template<typename Enum>
std::vector<Enum> allValues() noexcept;

} // namespace boxpp
