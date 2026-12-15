#pragma once

#include "ledger/core/StorageFailures.hpp"

#include <utility>

namespace ledger
{

template<class T>
bool StorageResult<T>::ok() const noexcept
{
  return !failure.has_value() && value.has_value();
}

template<class T>
StorageResult<T> StorageResult<T>::of(T value) noexcept
{
  return StorageResult{
    .value   = std::move(value),
    .failure = std::nullopt,
  };
}

template<class T>
StorageResult<T> StorageResult<T>::fail(StorageFailure failure) noexcept
{
  return StorageResult{
    .value   = std::nullopt,
    .failure = std::move(failure),
  };
}

template<class T>
StorageResult<T> StorageResult<T>::fail(const StorageFault fault, const std::string& message) noexcept
{
  return fail(storageFailure(fault, message));
}

} // namespace ledger
