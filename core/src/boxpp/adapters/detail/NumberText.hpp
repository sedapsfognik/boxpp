#pragma once

#include <optional>

#include <string_view>

namespace boxpp::detail
{

/// The whole of `text` as a T, or nullopt when it isn't one: not a number, out of T's range,
/// or followed by anything else. std::from_chars, so nothing throws (std::stoi and friends do,
/// and also accept "12abc" and wrap "-1" into an unsigned).
///
/// T is one of the eight fixed-width integers, float or double (instantiated in NumberText.cpp).
template<typename T>
std::optional<T> numberFromText(std::string_view text) noexcept;

} // namespace boxpp::detail
