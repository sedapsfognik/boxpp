#pragma once

#include "billing/core/Failures.hpp"

#include <optional>

namespace billing::storage
{

template<typename T, typename Work>
Outcome<T> run(BillingTx& tx, const Work& work) noexcept
{
  Outcome<T> out                             = Outcome<T>::fail(internal("a storage query didn't run"));
  const std::optional<BillingFailure> failed = tx.guarded(
    [&out, &work]() -> std::optional<BillingFailure>
    {
      out = work();
      return std::nullopt;
    });
  return failed ? Outcome<T>::fail(*failed) : out;
}

} // namespace billing::storage
