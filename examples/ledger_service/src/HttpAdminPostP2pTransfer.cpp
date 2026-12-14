#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostP2pTransfer.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /p2p/transfer on the `admin` server: player to player, one entry with one transfer. The
// sender's available balance must cover it (422 otherwise); the caller's idempotency key makes a
// retried request safe.

namespace
{
Receipt postItem(const P2pTransferred& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::p2p::transferred(body));
}
} // namespace

BOXPP_HTTP(LedgerService, P2pTransferred, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
