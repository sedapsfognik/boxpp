#pragma once

// The ledger's own row reading, beside boxpp's generic one (<boxpp/service/storage/postgres/PostgresRows.hpp>:
// modelFrom, modelsFrom, firstModel, idFrom, corrupt). It reads query results, which throws: call it
// only inside boxpp::guardedPostgres().

#include "ledger/core/ProtocolTypes.hpp"

#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger::pg
{

// The journal entry ids a query of ledger_journal_entry_link selected (its journal_entry_id column),
// in order.
template<class Rows>
boxpp::StorageResult<std::vector<JournalEntryId>> journalEntryIdsFrom(Rows&& result);

} // namespace ledger::pg

#include "ledger/storage/detail/PostgresRows.tpp"
