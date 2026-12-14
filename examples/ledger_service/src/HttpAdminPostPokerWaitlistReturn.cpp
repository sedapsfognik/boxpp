#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReturn.hpp"

#include "ledger/templates/poker/PokerTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /poker/waitlist/return on the `admin` server - leave a waitlist: the whole entry → available.
// WaitlistReturn: the whole entry back to available; the entry closes.

namespace
{
Receipt postItem(const PokerWaitlistReturned& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::templates::poker::waitlistReturned(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerWaitlistReturned, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
