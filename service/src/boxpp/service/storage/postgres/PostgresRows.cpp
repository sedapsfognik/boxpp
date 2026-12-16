#include <boxpp/service/storage/StorageErrors.hpp>
#include <boxpp/service/storage/postgres/PostgresRows.hpp>

namespace boxpp
{

StorageError corrupt(const std::string_view table, const std::string& why) noexcept
{
  return storageError(StorageErrorType::Corrupt, std::string(table) + ": a stored row breaks its model: " + why);
}

} // namespace boxpp
