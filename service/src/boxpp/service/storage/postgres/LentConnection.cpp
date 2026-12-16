#include <optional>
#include <utility>

#include <boxpp/service/storage/StorageErrors.hpp>
#include <boxpp/service/storage/postgres/GuardedPostgres.hpp>
#include <boxpp/service/storage/postgres/LentConnection.hpp>

namespace boxpp
{

StorageResult<PostgresConnectionGuard> lentConnection(const std::string_view database, const PostgresConnectionGuard::Lender& lend) noexcept
{
  return guardedPostgres<PostgresConnectionGuard>(database,
                                                  [database, &lend]
                                                  {
                                                    std::optional<PostgresConnectionGuard> guard = lend ? lend() : std::nullopt;
                                                    return guard ? StorageResult<PostgresConnectionGuard>::of(std::move(*guard))
                                                                 : StorageResult<PostgresConnectionGuard>::ofError(notConnected(database));
                                                  });
}

} // namespace boxpp
