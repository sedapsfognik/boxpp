#pragma once

#include <utility>

#include <boxpp/service/storage/StorageErrors.hpp>

namespace boxpp
{

template<typename T>
StorageResult<T> StorageResult<T>::of(T value) noexcept
{
  return StorageResult{
    .value = std::move(value),
    .error = std::nullopt,
  };
}

template<typename T>
StorageResult<T> StorageResult<T>::ofError(StorageError failure) noexcept
{
  return StorageResult{
    .value = std::nullopt,
    .error = std::move(failure),
  };
}

template<typename T>
StorageResult<T> StorageResult<T>::ofError(const StorageErrorType type, const std::string& message) noexcept
{
  return ofError(storageError(type, message));
}

template<typename T>
bool StorageResult<T>::ok() const noexcept
{
  return !failure.has_value() && value.has_value();
}

} // namespace boxpp
