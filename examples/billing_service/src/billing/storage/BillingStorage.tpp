#pragma once

#include "billing/core/Failures.hpp"

#include <chrono>
#include <utility>

#include <boxpp/service/databases/SqlTransaction.hpp>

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

  boxpp::SqlTransaction sql(std::move(*guard), "postgres 'billing'", outbox_);
  if (const std::optional<boxpp::Failure> begun = sql.begin(std::chrono::seconds(2)))
  {
    return boxpp::Outcome<T>::fail(*begun);
  }

  BillingTx tx(sql, ledgerAdmin_, events_);
  boxpp::Outcome<T> outcome = work(tx);
  if (!outcome.ok())
  {
    sql.rollback();
    return outcome;
  }

  if (const std::optional<boxpp::Failure> committed = sql.commit())
  {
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

  boxpp::SqlTransaction sql(std::move(*guard), "postgres 'billing'");
  BillingTx tx(sql, ledgerAdmin_, events_);
  return work(tx);
}

} // namespace billing
