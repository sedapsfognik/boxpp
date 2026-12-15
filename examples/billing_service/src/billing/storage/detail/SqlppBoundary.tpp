#pragma once

#include "billing/core/Failures.hpp"

namespace billing::storage
{

template<typename T, typename Work>
boxpp::Outcome<T> run(const Work& work) noexcept
{
  boxpp::Outcome<T> out                      = boxpp::Outcome<T>::fail(internal("a storage query didn't run"));
  const std::optional<boxpp::Failure> failed = guarded(
    [&out, &work]() -> std::optional<boxpp::Failure>
    {
      out = work();
      return std::nullopt;
    });
  return failed ? boxpp::Outcome<T>::fail(*failed) : out;
}

} // namespace billing::storage
