#pragma once

#include <boxpp/service/storage/StorageFailures.hpp>

namespace boxpp
{

template<typename T>
const T* valueOf(const StorageResult<T>& result) noexcept
{
  return result.ok() ? &*result.value : nullptr;
}

template<typename T>
StorageFailure failureOf(const StorageResult<T>& result) noexcept
{
  return result.failure ? *result.failure : storageFailure(StorageFault::Failed, "the storage returned no value");
}

} // namespace boxpp
