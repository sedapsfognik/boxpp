#include "service/LedgerService.hpp"

// The reversal of a journal entry, which the engine posts itself (its mirror image).

Receipt LedgerService::entryReversed(const EntryReversed& request) noexcept
{
  return getReceipt(getEngine().reverse(request.journal_entry_id(), request.reason_id(), request.actor(), request.comment()));
}
