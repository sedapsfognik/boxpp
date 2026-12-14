#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetEntriesJournalEntryId.hpp"

#include "src/glue/LedgerReads.hpp"

// GET /entries/{journal_entry_id} on the `public` server: one journal entry as the ledger stored it — the
// operation that posted it, why, and every transfer and posting — accounts, operations and reasons
// as the protocol's enums.

BOXPP_HTTP(LedgerService, JournalEntryRef, query)
{
  const ledger_service::ReadAnswer<JournalEntry> read = ledger_service::journalEntry(query->journal_entry_id());
  if (read.model)
  {
    return Result::ok(*read.model);
  }
  return read.missing ? Result::notFound(*read.missing) : Result::serviceUnavailable(read.unavailable);
}
