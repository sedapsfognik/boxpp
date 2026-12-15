#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReturn.hpp"

#include "glue/Batch.hpp"
#include "glue/Receipts.hpp"
#include "ledger/operations/poker/PokerOperations.hpp"

// POST /poker/waitlist/return on the `admin` server - leave a waitlist: the whole entry → available.
// WaitlistReturn: the whole entry back to available; the entry closes.

namespace
{
Receipt postItem(const PokerWaitlistReturned& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::poker::waitlistReturned(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerWaitlistReturned, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
