#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostEntryReverse.hpp"

#include "src/Ledger.hpp"

// POST /entry/reverse on the `admin` server: posts the mirror image of an entry. Entries are never
// edited or deleted; a reversal is the correction. At most once per entry (a repeat answers
// AlreadyPosted), and a reversal itself can't be reversed (422).

namespace
{
Receipt post(const EntryReversed& body) noexcept
{
  return ledger_service::answer(ledger_service::engine().reverse(
    body.journal_entry_id().value(), body.reason_id(), ledger_service::kServiceName, body.actor().value(), body.comment().value()));
}
} // namespace

BOXPP_HTTP(LedgerService, EntryReversed, items)
{
  return ledger_service::each<Result>(items, post);
}
