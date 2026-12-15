#pragma once

#include "billing/core/Failures.hpp"

#include <utility>

namespace billing
{

template<class T>
Outcome<T> BillingStorage::write(const std::function<Outcome<T>(BillingTx&)>& work) const noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = lend();
  if (!guard)
  {
    return Outcome<T>::fail(unavailable("postgres 'billing' is not connected"));
  }
  BillingTx tx(**guard);
  if (const std::optional<BillingFailure> begun = tx.execute("BEGIN"))
  {
    return Outcome<T>::fail(*begun);
  }
  if (const std::optional<BillingFailure> timeout = tx.execute("SET LOCAL lock_timeout = '2s'"))
  {
    tx.execute("ROLLBACK");
    return Outcome<T>::fail(*timeout);
  }
  Outcome<T> outcome = work(tx);
  if (!outcome.ok())
  {
    tx.execute("ROLLBACK");
    return outcome;
  }
  if (const std::optional<BillingFailure> committed = tx.execute("COMMIT"))
  {
    tx.execute("ROLLBACK");
    return Outcome<T>::fail(*committed);
  }
  return outcome;
}

template<class T>
Outcome<T> BillingStorage::read(const std::function<Outcome<T>(BillingTx&)>& work) const noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = lend();
  if (!guard)
  {
    return Outcome<T>::fail(unavailable("postgres 'billing' is not connected"));
  }
  BillingTx tx(**guard);
  return work(tx);
}

} // namespace billing
