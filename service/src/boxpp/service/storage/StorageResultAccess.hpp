#pragma once

// A storage result read: its value, or why there is none.

#include "generated/cpp/boxpp/StorageFailure.hpp"

#include <boxpp/service/storage/StorageResult.hpp>

namespace boxpp
{

/// The value of a storage call that went through, or nullptr (then failureOf() says why).
template<typename T>
const T* valueOf(const StorageResult<T>& result) noexcept;

/// Why a storage call has no value (or wasn't done): its failure, or Failed when the storage returned
/// neither.
template<typename T>
StorageFailure failureOf(const StorageResult<T>& result) noexcept;

} // namespace boxpp

#include <boxpp/service/storage/StorageResultAccess.tpp>
