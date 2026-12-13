#pragma once

#include <boxpp/CheckedAccess.hpp>
#include <gtest/gtest.h>

namespace ledger::test
{

template<class Container>
typename Container::value_type itemAt(const Container& container, const std::uint64_t index) noexcept
{
  const auto* const item = boxpp::elementAt(container, index);
  EXPECT_TRUE(item != nullptr) << "no element " << index << " (size " << container.size() << ")";
  return item ? *item : typename Container::value_type{};
}

template<class T>
const T* modelAt(const std::vector<T>& models, const std::uint64_t index) noexcept
{
  const auto* const item = boxpp::elementAt(models, index);
  EXPECT_TRUE(item != nullptr) << "no element " << index << " (size " << models.size() << ")";
  return item;
}

template<class Map>
typename Map::mapped_type valueOf(const Map& map, const typename Map::key_type& key) noexcept
{
  const auto* const value = boxpp::valueAt(map, key);
  EXPECT_TRUE(value != nullptr) << "no such key";
  return value ? *value : typename Map::mapped_type{};
}

template<class Map>
typename Map::mapped_type countOf(const Map& map, const typename Map::key_type& key) noexcept
{
  const auto* const value = boxpp::valueAt(map, key);
  return value ? *value : typename Map::mapped_type{};
}

template<class T>
std::optional<typename T::value_type> plain(const std::optional<T>& value) noexcept
{
  return value ? std::optional<typename T::value_type>(value->value()) : std::nullopt;
}

} // namespace ledger::test
