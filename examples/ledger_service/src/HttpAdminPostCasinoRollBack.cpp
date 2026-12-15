#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoRollBack.hpp"

#include "glue/Batch.hpp"
#include "glue/CasinoLegs.hpp"
#include "glue/LedgerReads.hpp"
#include "glue/Receipts.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"

// POST /casino/roll_back on the `admin` server - roll back earlier callbacks of a round.
// CasinoRollback (and CasinoRefund of a named bet): the targets' money back the other way.

namespace
{
Receipt postItem(const CasinoRolledBack& body) noexcept
{
  const ledger_service::CasinoLegs targets = ledger_service::casinoLegsOf(body.target_tx_ids());
  if (targets.unavailable)
  {
    return ledger_service::refusedReceipt(ledger::PostingResult::Unavailable, *targets.unavailable);
  }
  if (!targets.missing.empty())
  {
    return ledger_service::refusedReceipt(ledger::PostingResult::PreconditionFailed, "rollback target not posted: " + targets.missing);
  }
  return ledger_service::receiptOfPosting(ledger::operations::casino::rolledBack(body, targets.legs, targets.journalEntries));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoRolledBack, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
