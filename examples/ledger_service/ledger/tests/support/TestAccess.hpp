#pragma once

// Checked access for the tests (no subscript, .at() or front(): the no-crash policy covers tests
// too). A miss is a failed expectation, not a crash.

#include <cstdint>
#include <optional>
#include <vector>

namespace ledger::test
{

// Element `index`, or a failed expectation and a default value when there is none.
template<class Container>
typename Container::value_type itemAt(const Container& container, std::uint64_t index) noexcept;

// Element `index` of a vector of models (which have no default value), or a failed expectation and
// nullptr when there is none.
template<class T>
const T* modelAt(const std::vector<T>& models, std::uint64_t index) noexcept;

// The value under `key`, or a failed expectation and a default value when there is none.
template<class Map>
typename Map::mapped_type valueOf(const Map& map, const typename Map::key_type& key) noexcept;

// A count kept in a map: the value under `key`, 0 when there is none.
template<class Map>
typename Map::mapped_type countOf(const Map& map, const typename Map::key_type& key) noexcept;

// An optional strong value's plain value (a model's optional field, as the tests compare it).
template<class T>
std::optional<typename T::value_type> plain(const std::optional<T>& value) noexcept;

} // namespace ledger::test

#include "support/TestAccess.tpp"
