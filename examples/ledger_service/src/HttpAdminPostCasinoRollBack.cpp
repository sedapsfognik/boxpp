#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoRollBack.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/roll_back on the `admin` server - roll back earlier callbacks of a round.
// CasinoRollback (and CasinoRefund of a named bet): the targets' money back the other way.

namespace
{
Receipt post(const CasinoRolledBack& body) noexcept
{
  const auto legs = ledger_service::casinoLegs(body.target_tx_ids());
  if (legs.unavailable)
  {
    return ledger_service::refused(ledger::PostingResult::Unavailable, *legs.unavailable);
  }
  if (!legs.missing.empty())
  {
    return ledger_service::refused(ledger::PostingResult::PreconditionFailed, "rollback target not posted: " + legs.missing);
  }
  return ledger_service::answer(ledger::templates::casino::rolledBack(ledger_service::meta(body.reason_id()), body, legs.legs, legs.entries));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoRolledBack, items)
{
  return ledger_service::each<Result>(items, post);
}
