#pragma once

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

} // namespace boxpp
