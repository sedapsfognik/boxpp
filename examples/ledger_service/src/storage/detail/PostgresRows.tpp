#pragma once

#include <utility>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/PostgresRows.hpp>

namespace ledger::pg
{

template<class Rows>
boxpp::StorageResult<std::vector<JournalEntryId>> journalEntryIdsFrom(Rows&& result)
{
  std::vector<JournalEntryId> ids;
  for (const auto& row : result)
  {
    const boxpp::StorageResult<JournalEntryId> id = boxpp::idFrom<JournalEntryId>(row.journalEntryId.value(), "ledger_journal_entry_link");
    if (!id.ok())
    {
      return boxpp::StorageResult<std::vector<JournalEntryId>>::ofError(errorOf(id));
    }

    ids.push_back(*id.value);
  }

  return boxpp::StorageResult<std::vector<JournalEntryId>>::of(std::move(ids));
}

} // namespace ledger::pg
