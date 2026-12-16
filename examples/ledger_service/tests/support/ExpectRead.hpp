#pragma once

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger::test
{

// A read's value; a failed read fails the test (and gives the type's empty value).
template<class T>
T expectRead(const boxpp::StorageResult<T>& result) noexcept;
// The same for a type with no empty value (a strong type): `fallback` when the read failed.
template<class T>
T expectRead(const boxpp::StorageResult<T>& result, const T& fallback) noexcept;

} // namespace ledger::test

#include "support/ExpectRead.tpp"
