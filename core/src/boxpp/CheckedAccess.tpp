#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>

namespace boxpp
{

template<typename Container>
auto elementAt(Container& container, const std::uint64_t index) noexcept -> decltype(&*std::begin(container))
{
  if (index >= static_cast<std::uint64_t>(std::size(container)))
  {
    return nullptr;
  }

  return &*(std::begin(container) + static_cast<std::ptrdiff_t>(index));
}

template<typename Container>
auto firstOf(Container& container) noexcept -> decltype(&*std::begin(container))
{
  return elementAt(container, 0);
}

template<typename Container>
auto lastOf(Container& container) noexcept -> decltype(&*std::begin(container))
{
  const std::uint64_t size = static_cast<std::uint64_t>(std::size(container));
  return size == 0 ? nullptr : elementAt(container, size - 1);
}

template<typename Map, typename Key>
auto valueAt(Map& map, const Key& key) noexcept -> decltype(&map.begin()->second)
{
  const auto it = map.find(key);
  return it == map.end() ? nullptr : &it->second;
}

} // namespace boxpp
