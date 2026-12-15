#pragma once

#include <utility>

namespace billing
{

template<class T>
bool Outcome<T>::ok() const noexcept
{
  return value.has_value();
}

template<class T>
Outcome<T> Outcome<T>::of(T value) noexcept
{
  return Outcome{
    .value   = std::move(value),
    .failure = std::nullopt,
  };
}

template<class T>
Outcome<T> Outcome<T>::fail(BillingFailure failure) noexcept
{
  return Outcome{
    .value   = std::nullopt,
    .failure = std::move(failure),
  };
}

} // namespace billing
