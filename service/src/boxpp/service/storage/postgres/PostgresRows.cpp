#include <boxpp/service/storage/StorageFailures.hpp>
#include <boxpp/service/storage/postgres/PostgresRows.hpp>

namespace boxpp
{

StorageFailure corrupt(const std::string_view table, const std::string& why) noexcept
{
  return storageFailure(StorageFault::Corrupt, std::string(table) + ": a stored row breaks its model: " + why);
}

} // namespace boxpp
