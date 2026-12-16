#pragma once

#include <utility>

#include <boxpp/service/storage/StorageFailures.hpp>

namespace boxpp
{

template<typename T>
StorageResult<T> StorageResult<T>::of(T value) noexcept
{
  return StorageResult{
    .value   = std::move(value),
    .failure = std::nullopt,
  };
}

template<typename T>
StorageResult<T> StorageResult<T>::fail(StorageFailure failure) noexcept
{
  return StorageResult{
    .value   = std::nullopt,
    .failure = std::move(failure),
  };
}

template<typename T>
StorageResult<T> StorageResult<T>::fail(const StorageFault fault, const std::string& message) noexcept
{
  return fail(storageFailure(fault, message));
}

template<typename T>
bool StorageResult<T>::ok() const noexcept
{
  return !failure.has_value() && value.has_value();
}

} // namespace boxpp
