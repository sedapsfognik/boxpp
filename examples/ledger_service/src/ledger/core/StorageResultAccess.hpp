#pragma once

#include "StorageFailure.hpp"
#include "ledger/core/StorageResult.hpp"

namespace ledger
{

// The value of a storage call that went through, or nullptr (then failureOf() says why).
template<class T>
const T* valueOf(const StorageResult<T>& result) noexcept;

// Why a storage call has no value: its failure, or Failed when the storage returned neither.
template<class T>
StorageFailure failureOf(const StorageResult<T>& result) noexcept;

} // namespace ledger

#include "ledger/core/StorageResultAccess.tpp"
