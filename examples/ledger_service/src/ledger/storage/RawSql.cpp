#include "ledger/storage/RawSql.hpp"

#include "ledger/storage/LedgerDatabase.hpp"

#include <cstdint>
#include <fstream>
#include <sstream>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/postgres/GuardedPostgres.hpp>

namespace ledger::pg
{

namespace
{

// The whole file, or "" when it can't be read.
std::string fileText(const std::string& path) noexcept
{
  std::ifstream file(path);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

} // namespace

boxpp::StorageResult<void> execute(sqlpp::postgresql::connection& connection, const std::string& sql) noexcept
{
  return boxpp::guardedPostgres<void>(ledgerDatabase,
                                      [&]() -> boxpp::StorageResult<void>
                                      {
                                        connection.execute(sql);
                                        return boxpp::StorageResult<void>::of();
                                      });
}

boxpp::StorageResult<void> applyMigrationFile(sqlpp::postgresql::connection& connection, const std::string& path) noexcept
{
  const std::string migration = fileText(path);
  if (migration.empty())
  {
    return boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable, "can't read migration " + path);
  }

  // From the `up` marker (or the start) to the `down` marker (or the end).
  const std::uint64_t upMarker   = migration.find("-- migrate:up");
  const std::uint64_t downMarker = migration.find("-- migrate:down");
  const std::uint64_t upStart    = upMarker == std::string::npos ? 0 : upMarker;
  const std::uint64_t upLength   = downMarker == std::string::npos || downMarker < upStart ? UINT64_MAX : downMarker - upStart;
  return execute(connection, std::string(boxpp::slice(migration, upStart, upLength)));
}

} // namespace ledger::pg
