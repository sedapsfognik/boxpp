#pragma once

#include "ledger/core/StorageFailures.hpp"

namespace ledger
{

template<class T>
const T* valueOf(const StorageResult<T>& result) noexcept
{
  return result.ok() ? &*result.value : nullptr;
}

template<class T>
StorageFailure failureOf(const StorageResult<T>& result) noexcept
{
  return result.failure ? *result.failure : storageFailure(StorageFault::Failed, "the storage returned no value");
}

} // namespace ledger
