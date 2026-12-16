#include "support/MemoryRows.hpp"

#include "AccountData.hpp"
#include "CheckpointData.hpp"
#include "JournalEntryData.hpp"
#include "TransferData.hpp"
#include "ledger/core/ExpectValid.hpp"

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger
{

boxpp::StorageError missingRow(const std::string& what, const std::uint64_t id) noexcept
{
  return storageError(boxpp::StorageErrorType::Unavailable, "no " + what + " " + std::to_string(id));
}

template<class Id, class Row>
Id nextIdOf(const std::map<Id, Row>& table) noexcept
{
  const std::uint64_t count = table.size();
  return expectValid(Id::create(count + 1), "a memory storage id");
}

template<class Id, class Row>
boxpp::StorageResult<std::optional<Row>> copyOf(const std::map<Id, Row>& table, const Id& id) noexcept
{
  const Row* const row = boxpp::valueAt(table, id);
  return boxpp::StorageResult<std::optional<Row>>::of(row ? std::optional<Row>(*row) : std::nullopt);
}

template<class Id, class Row>
std::vector<Row> rowsAfter(const std::map<Id, Row>& table, const std::optional<Id>& after, const std::uint64_t limit) noexcept
{
  std::vector<Row> rows;
  for (auto it = after ? table.upper_bound(*after) : table.begin(); it != table.end() && rows.size() < limit; ++it)
  {
    rows.push_back(it->second);
  }

  return rows;
}

std::vector<JournalEntryId> linkedTo(const std::map<JournalEntryLink, std::set<JournalEntryId>>& index, const JournalEntryLink& link) noexcept
{
  const std::set<JournalEntryId>* const ids = boxpp::valueAt(index, link);
  return ids ? std::vector<JournalEntryId>(ids->begin(), ids->end()) : std::vector<JournalEntryId>{};
}

// The tables MemoryTables has.
template AccountId nextIdOf(const std::map<AccountId, AccountData>&) noexcept;
template JournalEntryId nextIdOf(const std::map<JournalEntryId, JournalEntryData>&) noexcept;
template TransferId nextIdOf(const std::map<TransferId, TransferData>&) noexcept;

template boxpp::StorageResult<std::optional<AccountData>> copyOf(const std::map<AccountId, AccountData>&, const AccountId&) noexcept;
template boxpp::StorageResult<std::optional<CheckpointData>> copyOf(const std::map<AccountId, CheckpointData>&, const AccountId&) noexcept;
template boxpp::StorageResult<std::optional<JournalEntryData>> copyOf(const std::map<JournalEntryId, JournalEntryData>&, const JournalEntryId&) noexcept;
template boxpp::StorageResult<std::optional<JournalEntryId>> copyOf(const std::map<JournalEntryId, JournalEntryId>&, const JournalEntryId&) noexcept;

template std::vector<AccountData> rowsAfter(const std::map<AccountId, AccountData>&, const std::optional<AccountId>&, std::uint64_t) noexcept;
template std::vector<JournalEntryData>
rowsAfter(const std::map<JournalEntryId, JournalEntryData>&, const std::optional<JournalEntryId>&, std::uint64_t) noexcept;

} // namespace ledger
