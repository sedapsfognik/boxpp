#pragma once

#include "billing/storage/BillingDatabase.hpp"

#include <chrono>
#include <string>
#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/LentConnection.hpp>

namespace billing
{

template<class T>
boxpp::ServiceResult<T> BillingStorage::write(const std::function<boxpp::ServiceResult<T>(BillingTx&)>& work) const noexcept
{
  boxpp::StorageResult<boxpp::PostgresConnectionGuard> lent = boxpp::lentConnection(billingDatabase, lender_);
  if (!lent.value)
  {
    return boxpp::ServiceResult<T>::ofError(boxpp::asServiceError(boxpp::errorOf(lent)));
  }

  boxpp::SqlTransaction sql(std::move(*lent.value), std::string(billingDatabase), outbox_);
  if (const boxpp::StorageResult<void> begun = sql.begin(std::chrono::seconds(2)); !begun.ok())
  {
    return boxpp::ServiceResult<T>::ofError(boxpp::asServiceError(boxpp::errorOf(begun)));
  }

  BillingTx tx(sql, ledgerAdmin_, events_);
  boxpp::ServiceResult<T> outcome = work(tx);
  if (!outcome.ok())
  {
    sql.rollback();
    return outcome;
  }

  if (const boxpp::StorageResult<void> committed = sql.commit(); !committed.ok())
  {
    return boxpp::ServiceResult<T>::ofError(boxpp::asServiceError(boxpp::errorOf(committed)));
  }

  return outcome;
}

template<class T>
boxpp::ServiceResult<T> BillingStorage::read(const std::function<boxpp::ServiceResult<T>(BillingTx&)>& work) const noexcept
{
  boxpp::StorageResult<boxpp::PostgresConnectionGuard> lent = boxpp::lentConnection(billingDatabase, lender_);
  if (!lent.value)
  {
    return boxpp::ServiceResult<T>::ofError(boxpp::asServiceError(boxpp::errorOf(lent)));
  }

  boxpp::SqlTransaction sql(std::move(*lent.value), std::string(billingDatabase));
  BillingTx tx(sql, ledgerAdmin_, events_);
  return work(tx);
}

template<class T>
boxpp::StorageResult<T> BillingStorage::readStored(const std::function<boxpp::StorageResult<T>(BillingTx&)>& work) const noexcept
{
  return boxpp::SqlTransaction::outside<T>(lender_,
                                           billingDatabase,
                                           [this, &work](boxpp::SqlTransaction& sql)
                                           {
                                             BillingTx tx(sql, ledgerAdmin_, events_);
                                             return work(tx);
                                           });
}

} // namespace billing
