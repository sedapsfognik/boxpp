#pragma once

#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>

namespace boxpp
{

template<typename T, typename Work>
Outcome<T> SqlTransaction::run(const Work& work) const noexcept
{
  Outcome<T> out                      = Outcome<T>::fail(internal(database_ + ": a query didn't run"));
  const std::optional<Failure> failed = guarded(
    [&out, &work]() -> std::optional<Failure>
    {
      out = work();
      return std::nullopt;
    });
  return failed ? Outcome<T>::fail(*failed) : out;
}

template<typename Client>
typename Client::AtLeastOnce SqlTransaction::atLeastOnce(const Client& /*client*/, std::optional<std::string> orderingKey) noexcept
{
  // The form is the client's type's: a call names its client, never the client's settings.
  return typename Client::AtLeastOnce(*this, std::move(orderingKey));
}

} // namespace boxpp
