#pragma once

#include <cstdint>
#include <iterator>

#include <string_view>

/// Checked access for boxpp's no-crash policy (.claude/rules/cpp-code.md, "No crash"):
/// nothing here is undefined behaviour or throws. An index, a key or a position that isn't
/// there gives nullptr, '\0' or an empty view, which the caller checks; never `c[i]`,
/// `c.front()`, `c.back()` or `s.substr(pos)`. (`c.at(i)` is allowed where a miss is a bug.)
namespace boxpp
{

/// Element `index` of a random-access container (std::vector, std::array, std::string,
/// std::string_view, a C array), or nullptr when the index is out of range.
template<typename Container>
auto elementAt(Container& container, std::uint64_t index) noexcept -> decltype(&*std::begin(container));

/// The first element, or nullptr when the container is empty.
template<typename Container>
auto firstOf(Container& container) noexcept -> decltype(&*std::begin(container));

/// The last element, or nullptr when the container is empty.
template<typename Container>
auto lastOf(Container& container) noexcept -> decltype(&*std::begin(container));

/// The value mapped to `key` (std::map, std::unordered_map, a transparent comparator's
/// heterogeneous key), or nullptr when there is none. Never inserts, unlike `map[key]`.
template<typename Map, typename Key>
auto valueAt(Map& map, const Key& key) noexcept -> decltype(&map.begin()->second);

/// Character `index` of `text`, or '\0' past its end: for parsers that look ahead.
char charAt(std::string_view text, std::uint64_t index) noexcept;

/// `length` characters of `text` from `position`, clamped to the text: never throws (where
/// std::string::substr and std::string_view::substr throw past the end).
std::string_view slice(std::string_view text, std::uint64_t position, std::uint64_t length = UINT64_MAX) noexcept;

} // namespace boxpp

#include "CheckedAccess.tpp"
