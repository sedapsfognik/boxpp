#pragma once

#include <optional>
#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace boxpp
{

template<typename T>
ServiceResult<T> ServiceResult<T>::of(T value) noexcept
{
  return ServiceResult{
    .value = std::move(value),
    .error = std::nullopt,
  };
}

template<typename T>
template<typename Made>
ServiceResult<T> ServiceResult<T>::of(const CreateResult<Made>& made) noexcept
{
  if (!made.model)
  {
    return ofError(internal(made.error.value_or("no model")));
  }

  return of(*made.model);
}

template<typename T>
template<typename Stored>
ServiceResult<T> ServiceResult<T>::of(const StorageResult<Stored>& stored) noexcept
{
  if (!stored.ok() || !stored.value)
  {
    return ofError(asServiceError(errorOf(stored)));
  }

  return of(*stored.value);
}

template<typename T>
ServiceResult<T> ServiceResult<T>::ofError(ServiceError failure) noexcept
{
  return ServiceResult{
    .value = std::nullopt,
    .error = std::move(failure),
  };
}

template<typename T>
ServiceResult<T> ServiceResult<T>::ofError(const StorageError& failure) noexcept
{
  return ofError(asServiceError(failure));
}

template<typename T>
bool ServiceResult<T>::ok() const noexcept
{
  return value.has_value();
}

} // namespace boxpp
