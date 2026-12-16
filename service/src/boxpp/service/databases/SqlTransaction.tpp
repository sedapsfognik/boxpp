#pragma once

#include <string>
#include <utility>

#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/GuardedPostgres.hpp>
#include <boxpp/service/storage/postgres/LentConnection.hpp>

#include <string_view>

namespace boxpp
{

template<typename T, typename Work>
StorageResult<T> SqlTransaction::outside(const PostgresConnectionGuard::Lender& lend, const std::string_view database, const Work& work) noexcept
{
  StorageResult<PostgresConnectionGuard> lent = lentConnection(database, lend);
  if (!lent.value)
  {
    return StorageResult<T>::ofError(errorOf(lent));
  }

  SqlTransaction sql(std::move(*lent.value), std::string(database));
  return work(sql);
}

template<typename T, typename Work>
StorageResult<T> SqlTransaction::run(const Work& work) const noexcept
{
  return guardedPostgres<T>(database_, work);
}

template<typename Client>
typename Client::AtLeastOnce SqlTransaction::atLeastOnce(const Client& /*client*/, std::optional<std::string> orderingKey) noexcept
{
  // The form is the client's type's: a call names its client, never the client's settings.
  return typename Client::AtLeastOnce(*this, std::move(orderingKey));
}

} // namespace boxpp
