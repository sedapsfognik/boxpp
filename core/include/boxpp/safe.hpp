#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>

#include <string_view>
#include <type_traits>

/// Checked access for boxpp's no-crash policy (.claude/rules/cpp-code.md, "No crash"):
/// nothing here is undefined behaviour or throws. An index, a key or a position that isn't
/// there gives nullptr, '\0' or an empty view, which the caller checks; never `c[i]`,
/// `c.front()`, `c.back()` or `s.substr(pos)`. (`c.at(i)` is allowed where a miss is a bug.)
namespace boxpp
{

/// Element `index` of a random-access container (std::vector, std::array, std::string,
/// std::string_view, a C array), or nullptr when the index is out of range.
template<typename Container>
auto elementAt(Container& container, const std::uint64_t index) noexcept -> decltype(&*std::begin(container))
{
  if (index >= static_cast<std::uint64_t>(std::size(container)))
  {
    return nullptr;
  }
  return &*(std::begin(container) + static_cast<std::ptrdiff_t>(index));
}

/// The first element, or nullptr when the container is empty.
template<typename Container>
auto firstOf(Container& container) noexcept -> decltype(&*std::begin(container))
{
  return elementAt(container, 0);
}

/// The last element, or nullptr when the container is empty.
template<typename Container>
auto lastOf(Container& container) noexcept -> decltype(&*std::begin(container))
{
  const auto size = static_cast<std::uint64_t>(std::size(container));
  return size == 0 ? nullptr : elementAt(container, size - 1);
}

/// The value mapped to `key` (std::map, std::unordered_map, a transparent comparator's
/// heterogeneous key), or nullptr when there is none. Never inserts, unlike `map[key]`.
template<typename Map, typename Key>
auto valueAt(Map& map, const Key& key) noexcept -> decltype(&map.begin()->second)
{
  const auto it = map.find(key);
  return it == map.end() ? nullptr : &it->second;
}

/// Character `index` of `text`, or '\0' past its end: for parsers that look ahead.
inline char charAt(const std::string_view text, const std::uint64_t index) noexcept
{
  const char* const c = elementAt(text, index);
  return c == nullptr ? '\0' : *c;
}

/// `length` characters of `text` from `position`, clamped to the text: never throws (where
/// std::string::substr and std::string_view::substr throw past the end).
inline std::string_view slice(const std::string_view text, const std::uint64_t position, const std::uint64_t length = UINT64_MAX) noexcept
{
  const auto size = static_cast<std::uint64_t>(text.size());
  if (position >= size)
  {
    return {};
  }
  const std::uint64_t available = size - position;
  const std::uint64_t taken     = length < available ? length : available;
  return std::string_view(text.data() + position, static_cast<std::string_view::size_type>(taken));
}

} // namespace boxpp
