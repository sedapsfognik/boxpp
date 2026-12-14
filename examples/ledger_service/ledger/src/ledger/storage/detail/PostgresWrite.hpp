#pragma once

#include "JournalEntryWriteData.hpp"
#include "WrittenJournalEntryData.hpp"
#include "ledger/core/StorageResult.hpp"

#include <sqlpp11/postgresql/connection.h>

namespace ledger::pg
{

// Writes one posting in one statement, one round trip while its accounts are locked: the journal
// entry (ON CONFLICT DO NOTHING), its links, its transfers (ids from their sequence, in order), their
// postings, and every account's new balance and seq, each guarded by the seq the engine locked, and
// its close. A Duplicate failure when the idempotency key or the reversed journal entry is already
// recorded (nothing is written, the transaction stays usable); a ConcurrencyViolation when a seq
// guard fails (the caller rolls back). Values travel as parameters (libpq's PQexecParams), never in
// the statement's text.
StorageResult<WrittenJournalEntryData> writeJournalEntry(sqlpp::postgresql::connection& connection, const JournalEntryWriteData& write) noexcept;

} // namespace ledger::pg
