#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostEntryReverse.hpp"

#include "src/glue/Batch.hpp"
#include "src/glue/LedgerLifetime.hpp"
#include "src/glue/Receipts.hpp"

// POST /entry/reverse on the `admin` server: posts the mirror image of an entry. Entries are never
// edited or deleted; a reversal is the correction. At most once per entry (a repeat answers
// AlreadyPosted), and a reversal itself can't be reversed (422).

namespace
{
Receipt postItem(const EntryReversed& body) noexcept
{
  return ledger_service::receiptOf(ledger_service::engine().reverse(body.journal_entry_id(), body.reason_id(), body.actor(), body.comment()));
}
} // namespace

BOXPP_HTTP(LedgerService, EntryReversed, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
