#include "ledger/storage/RawSql.hpp"

#include "ledger/core/StorageFailures.hpp"
#include "ledger/storage/detail/SqlppBoundary.hpp"

#include <cstdint>
#include <fstream>
#include <sstream>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::pg
{

namespace
{

// The whole file, or "" when it can't be read.
std::string fileText(const std::string& path) noexcept
{
  std::ifstream in(path);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

} // namespace

StorageStatus execute(sqlpp::postgresql::connection& connection, const std::string& sql) noexcept
{
  return guardedStatus(
    [&]() -> StorageStatus
    {
      connection.execute(sql);
      return std::nullopt;
    });
}

StorageStatus applyMigrationFile(sqlpp::postgresql::connection& connection, const std::string& path) noexcept
{
  const std::string all = fileText(path);
  if (all.empty())
  {
    return storageFailure(StorageFault::Failed, "can't read migration " + path);
  }
  const std::uint64_t up   = all.find("-- migrate:up");
  const std::uint64_t down = all.find("-- migrate:down");
  const std::uint64_t from = up == std::string::npos ? 0 : up;
  return execute(connection, std::string(boxpp::slice(all, from, down == std::string::npos || down < from ? UINT64_MAX : down - from)));
}

} // namespace ledger::pg
