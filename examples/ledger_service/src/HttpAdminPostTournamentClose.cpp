#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentClose.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /tournament/close on the `admin` server - the tournament is over: what is left in the pool → the house.
// TournamentPoolClose: the pool's rest → house_fee_income; pool and issuer closed.

namespace
{
Receipt postItem(const TournamentClosed& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::tournament::closed(body));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentClosed, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
