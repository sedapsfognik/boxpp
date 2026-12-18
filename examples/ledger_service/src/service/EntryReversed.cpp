#include "service/LedgerService.hpp"

// The reversal of a journal entry, which the engine posts itself (its mirror image).

Receipt LedgerService::entryReversed(const EntryReversed& request) noexcept
{
  return getReceipt(getEngine().reverse(request.journalEntryId(), request.reasonId(), request.actor(), request.comment()));
}
