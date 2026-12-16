#pragma once

#include <optional>
#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace boxpp
{

template<typename T>
ServiceResult<T> ServiceResult<T>::of(T value) noexcept
{
  return ServiceResult{
    .value   = std::move(value),
    .failure = std::nullopt,
  };
}

template<typename T>
template<typename Made>
ServiceResult<T> ServiceResult<T>::of(const CreateResult<Made>& made) noexcept
{
  if (!made.model)
  {
    return fail(internal(made.error.value_or("no model")));
  }

  return of(*made.model);
}

template<typename T>
template<typename Stored>
ServiceResult<T> ServiceResult<T>::of(const StorageResult<Stored>& stored) noexcept
{
  if (!stored.ok() || !stored.value)
  {
    return fail(asFailure(failureOf(stored)));
  }

  return of(*stored.value);
}

template<typename T>
ServiceResult<T> ServiceResult<T>::fail(Failure failure) noexcept
{
  return ServiceResult{
    .value   = std::nullopt,
    .failure = std::move(failure),
  };
}

template<typename T>
ServiceResult<T> ServiceResult<T>::fail(const StorageFailure& failure) noexcept
{
  return fail(asFailure(failure));
}

template<typename T>
bool ServiceResult<T>::ok() const noexcept
{
  return value.has_value();
}

} // namespace boxpp
