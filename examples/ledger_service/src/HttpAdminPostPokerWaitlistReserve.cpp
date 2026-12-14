#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReserve.hpp"

#include "ledger/operations/poker/PokerOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /poker/waitlist/reserve on the `admin` server - join a waitlist: available → the entry.
// WaitlistReserve: available → player_in_waitlist(entry).

namespace
{
Receipt postItem(const PokerWaitlistReserved& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::poker::waitlistReserved(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerWaitlistReserved, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
