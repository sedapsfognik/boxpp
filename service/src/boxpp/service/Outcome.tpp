#pragma once

#include <optional>
#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/Outcome.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace boxpp
{

template<typename T>
Outcome<T> Outcome<T>::of(T value) noexcept
{
  return Outcome{
    .value   = std::move(value),
    .failure = std::nullopt,
  };
}

template<typename T>
template<typename Made>
Outcome<T> Outcome<T>::of(const CreateResult<Made>& made) noexcept
{
  if (!made.model)
  {
    return fail(internal(made.error.value_or("no model")));
  }

  return of(*made.model);
}

template<typename T>
template<typename Stored>
Outcome<T> Outcome<T>::of(const StorageResult<Stored>& stored) noexcept
{
  if (!stored.ok() || !stored.value)
  {
    return fail(asFailure(failureOf(stored)));
  }

  return of(*stored.value);
}

template<typename T>
Outcome<T> Outcome<T>::fail(Failure failure) noexcept
{
  return Outcome{
    .value   = std::nullopt,
    .failure = std::move(failure),
  };
}

template<typename T>
Outcome<T> Outcome<T>::fail(const StorageFailure& failure) noexcept
{
  return fail(asFailure(failure));
}

template<typename T>
bool Outcome<T>::ok() const noexcept
{
  return value.has_value();
}

} // namespace boxpp
