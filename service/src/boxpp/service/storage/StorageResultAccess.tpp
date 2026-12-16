#pragma once

#include <boxpp/service/storage/StorageErrors.hpp>

namespace boxpp
{

template<typename T>
const T* valueOf(const StorageResult<T>& result) noexcept
{
  return result.ok() ? &*result.value : nullptr;
}

template<typename T>
StorageError errorOf(const StorageResult<T>& result) noexcept
{
  return result.error ? *result.error : storageError(StorageErrorType::Unavailable, "the storage returned no value");
}

} // namespace boxpp
