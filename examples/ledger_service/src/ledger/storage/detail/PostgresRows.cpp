#include "ledger/storage/detail/PostgresRows.hpp"

#include "ledger/core/AsResult.hpp"

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger::pg
{

boxpp::StorageFailure corrupt(const std::string_view table, const std::string& why) noexcept
{
  return storageFailure(boxpp::StorageFault::Corrupt, std::string(table) + ": a stored row breaks its model: " + why);
}

template<class Id>
boxpp::StorageResult<Id> idFrom(const std::int64_t raw, const std::string_view table) noexcept
{
  if (raw < 0)
  {
    return boxpp::StorageResult<Id>::fail(corrupt(table, "a negative id"));
  }

  const Result<Id> id = asResult(Id::create(static_cast<std::uint64_t>(raw)));
  return id.value ? boxpp::StorageResult<Id>::of(*id.value) : boxpp::StorageResult<Id>::fail(corrupt(table, id.error));
}

// The ids the ledger's tables have.
template boxpp::StorageResult<AccountId> idFrom(std::int64_t, std::string_view) noexcept;
template boxpp::StorageResult<JournalEntryId> idFrom(std::int64_t, std::string_view) noexcept;
template boxpp::StorageResult<TransferId> idFrom(std::int64_t, std::string_view) noexcept;

} // namespace ledger::pg
