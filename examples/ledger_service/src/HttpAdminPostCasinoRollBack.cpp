#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoRollBack.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

using boxpp::HttpResult;

// POST /casino/roll_back on the `admin` server - roll back earlier callbacks of a round.
// CasinoRollback (and CasinoRefund of a named bet): the targets' money back the other way.

BOXPP_HTTP(LedgerService, CasinoRolledBack, body)
{
  const auto legs = ledger_service::casinoLegs(body->targets());
  if (legs.unavailable)
  {
    return HttpResult<Receipt>(Pistache::Http::Code::Service_Unavailable, *legs.unavailable);
  }
  if (!legs.missing.empty())
  {
    return HttpResult<Receipt>(Pistache::Http::Code::Unprocessable_Entity, "rollback target not posted: " + legs.missing);
  }
  const ledger::templates::casino::RollbackArgs rollback{
    .player         = body->player().value(),
    .unit           = ledger_service::unitOf(*body->money_config()),
    .aggregator     = body->aggregator().value(),
    .roundId        = body->round().value(),
    .aggregatorTxId = body->tx().value(),
    .bonusId        = ledger_service::textOf(body->bonus()),
    .targetTxIds    = body->targets(),
    .targetEntries  = legs.entries,
    .legs           = legs.legs,
  };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::casino::rolledBack(ledger_service::meta(body->reason()), rollback)));
}
