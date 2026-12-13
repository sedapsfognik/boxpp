#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetEntriesJournalEntryId.hpp"

#include "src/Ledger.hpp"

// GET /entries/{entry} on the `public` server: one journal entry as the ledger stored it — the
// template that posted it, why, and every transfer and posting — accounts, templates and reasons
// as the protocol's enums.

BOXPP_HTTP(LedgerService, JournalEntryRef, query)
{
  const auto read = ledger_service::journalEntry(query->journal_entry_id().value());
  if (read.unavailable)
  {
    return Result::serviceUnavailable(*read.unavailable);
  }
  if (read.missing)
  {
    return Result::notFound(*read.missing);
  }
  return Result::ok(read.model);
}
