#include "ledger/storage/detail/PostgresRows.hpp"

#include "ledger/core/AsResult.hpp"
#include "ledger/core/StorageFailures.hpp"

namespace ledger::pg
{

StorageFailure corrupt(const std::string_view table, const std::string& why) noexcept
{
  return storageFailure(StorageFault::Corrupt, std::string(table) + ": a stored row breaks its model: " + why);
}

template<class Id>
StorageResult<Id> idFrom(const std::int64_t raw, const std::string_view table) noexcept
{
  if (raw < 0)
  {
    return StorageResult<Id>::fail(corrupt(table, "a negative id"));
  }

  const Result<Id> id = asResult(Id::create(static_cast<std::uint64_t>(raw)));
  return id.value ? StorageResult<Id>::of(*id.value) : StorageResult<Id>::fail(corrupt(table, id.error));
}

// The ids the ledger's tables have.
template StorageResult<AccountId> idFrom(std::int64_t, std::string_view) noexcept;
template StorageResult<JournalEntryId> idFrom(std::int64_t, std::string_view) noexcept;
template StorageResult<TransferId> idFrom(std::int64_t, std::string_view) noexcept;

} // namespace ledger::pg
