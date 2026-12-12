#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoRollBack.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/roll_back on the `admin` server - roll back earlier callbacks of a round.
// CasinoRollback (and CasinoRefund of a named bet): the targets' money back the other way.

namespace
{
Receipt post(const CasinoRolledBack& body) noexcept
{
  const auto legs = ledger_service::casinoLegs(body.targets());
  if (legs.unavailable)
  {
    return ledger_service::refused(ledger::PostingResult::Unavailable, *legs.unavailable);
  }
  if (!legs.missing.empty())
  {
    return ledger_service::refused(ledger::PostingResult::PreconditionFailed, "rollback target not posted: " + legs.missing);
  }
  const ledger::templates::casino::RollbackArgs rollback{
    .player         = body.player().value(),
    .unit           = ledger_service::unitOf(*body.money_config()),
    .aggregator     = body.aggregator().value(),
    .roundId        = body.round().value(),
    .aggregatorTxId = body.tx().value(),
    .bonusId        = ledger_service::textOf(body.bonus()),
    .targetTxIds    = ledger_service::textsOf(body.targets()),
    .targetEntries  = legs.entries,
    .legs           = legs.legs,
  };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::casino::rolledBack(ledger_service::meta(body.reason()), rollback)));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoRolledBack, items)
{
  return ledger_service::each<Result>(items, post);
}
