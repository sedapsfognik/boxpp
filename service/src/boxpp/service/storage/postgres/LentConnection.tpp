#pragma once

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/GuardedPostgres.hpp>

namespace boxpp
{

template<typename T>
StorageResult<T> onLentConnection(const std::string_view database,
                                  const PostgresConnectionGuard::Lender& lend,
                                  const std::function<StorageResult<T>(sqlpp::postgresql::connection&)>& query) noexcept
{
  StorageResult<PostgresConnectionGuard> lent = lentConnection(database, lend);
  if (!lent.value)
  {
    return StorageResult<T>::ofError(errorOf(lent));
  }

  PostgresConnectionGuard& guard = *lent.value;
  return guardedPostgres<T>(database,
                            [&guard, &query]
                            {
                              return query(*guard);
                            });
}

} // namespace boxpp
