#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetEntriesEntry.hpp"

#include "src/Ledger.hpp"

// GET /entries/{entry} on the `public` server: one journal entry as the ledger stored it — the
// template that posted it, why, and every transfer and posting — accounts, templates and reasons
// as the protocol's enums.

BOXPP_HTTP(LedgerService, EntryRef, query)
{
  return ledger_service::journalEntry(query->entry().value());
}
