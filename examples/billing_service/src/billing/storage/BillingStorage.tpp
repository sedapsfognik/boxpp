#pragma once

#include <chrono>
#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/storage/StorageFailures.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing
{

template<class T>
boxpp::Outcome<T> BillingStorage::write(const std::function<boxpp::Outcome<T>(BillingTx&)>& work) const noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = lend();
  if (!guard)
  {
    return boxpp::Outcome<T>::fail(boxpp::asFailure(boxpp::storageFailure(boxpp::StorageFault::Failed, "postgres 'billing' is not connected")));
  }

  boxpp::SqlTransaction sql(std::move(*guard), "postgres 'billing'", outbox_);
  if (const boxpp::StorageResult<void> begun = sql.begin(std::chrono::seconds(2)); !begun.ok())
  {
    return boxpp::Outcome<T>::fail(boxpp::asFailure(boxpp::failureOf(begun)));
  }

  BillingTx tx(sql, ledgerAdmin_, events_);
  boxpp::Outcome<T> outcome = work(tx);
  if (!outcome.ok())
  {
    sql.rollback();
    return outcome;
  }

  if (const boxpp::StorageResult<void> committed = sql.commit(); !committed.ok())
  {
    return boxpp::Outcome<T>::fail(boxpp::asFailure(boxpp::failureOf(committed)));
  }

  return outcome;
}

template<class T>
boxpp::Outcome<T> BillingStorage::read(const std::function<boxpp::Outcome<T>(BillingTx&)>& work) const noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = lend();
  if (!guard)
  {
    return boxpp::Outcome<T>::fail(boxpp::asFailure(boxpp::storageFailure(boxpp::StorageFault::Failed, "postgres 'billing' is not connected")));
  }

  boxpp::SqlTransaction sql(std::move(*guard), "postgres 'billing'");
  BillingTx tx(sql, ledgerAdmin_, events_);
  return work(tx);
}

template<class T>
boxpp::StorageResult<T> BillingStorage::readStored(const std::function<boxpp::StorageResult<T>(BillingTx&)>& work) const noexcept
{
  std::optional<boxpp::PostgresConnectionGuard> guard = lend();
  if (!guard)
  {
    return boxpp::StorageResult<T>::fail(boxpp::StorageFault::Failed, "postgres 'billing' is not connected");
  }

  boxpp::SqlTransaction sql(std::move(*guard), "postgres 'billing'");
  BillingTx tx(sql, ledgerAdmin_, events_);
  return work(tx);
}

} // namespace billing
