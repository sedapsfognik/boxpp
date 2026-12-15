#pragma once

#include "billing/core/Failures.hpp"

#include <utility>

namespace billing
{

template<class T>
boxpp::Outcome<T> BillingStorage::write(const std::function<boxpp::Outcome<T>(BillingTx&)>& work) const noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = lend();
  if (!guard)
  {
    return boxpp::Outcome<T>::fail(unavailable("postgres 'billing' is not connected"));
  }
  BillingTx tx(**guard);
  if (const std::optional<boxpp::Failure> begun = tx.execute("BEGIN"))
  {
    return boxpp::Outcome<T>::fail(*begun);
  }
  if (const std::optional<boxpp::Failure> timeout = tx.execute("SET LOCAL lock_timeout = '2s'"))
  {
    tx.execute("ROLLBACK");
    return boxpp::Outcome<T>::fail(*timeout);
  }
  boxpp::Outcome<T> outcome = work(tx);
  if (!outcome.ok())
  {
    tx.execute("ROLLBACK");
    return outcome;
  }
  if (const std::optional<boxpp::Failure> committed = tx.execute("COMMIT"))
  {
    tx.execute("ROLLBACK");
    return boxpp::Outcome<T>::fail(*committed);
  }
  return outcome;
}

template<class T>
boxpp::Outcome<T> BillingStorage::read(const std::function<boxpp::Outcome<T>(BillingTx&)>& work) const noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = lend();
  if (!guard)
  {
    return boxpp::Outcome<T>::fail(unavailable("postgres 'billing' is not connected"));
  }
  BillingTx tx(**guard);
  return work(tx);
}

} // namespace billing
