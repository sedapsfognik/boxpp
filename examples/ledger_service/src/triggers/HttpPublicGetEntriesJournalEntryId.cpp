#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetEntriesJournalEntryId.hpp"

#include "service/LedgerService.hpp"

// GET /entries/{journal_entry_id} on the `public` server: one journal entry as the ledger stored it — the
// operation that posted it, why, and every transfer and posting — accounts, operations and reasons
// as the protocol's enums. None with that id is 200 with null (a read), a database that is down or busy a 503.

BOXPP_HTTP(LedgerService, LedgerService& service, JournalEntryRef query)
{
  return Result::of(service.getJournalEntry(query->journalEntryId()));
}
