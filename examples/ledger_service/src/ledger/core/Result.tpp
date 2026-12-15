#pragma once

#include <utility>

namespace ledger
{

template<class T>
bool Result<T>::ok() const noexcept
{
  return value.has_value();
}

template<class T>
Result<T> Result<T>::of(T value) noexcept
{
  return Result{
    .value = std::move(value),
    .error = {},
  };
}

template<class T>
Result<T> Result<T>::fail(std::string error) noexcept
{
  return Result{
    .value = std::nullopt,
    .error = std::move(error),
  };
}

} // namespace ledger
