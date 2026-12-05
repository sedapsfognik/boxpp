#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoRollbacks.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/casino.h"

using boxpp::HttpResult;

// POST /casino/rollbacks on the `admin` server - roll back earlier callbacks of a round.
// CasinoRollback (and CasinoRefund of a named bet): the targets' money back the other way.

// clang-format off
BOXPP_HTTP(LedgerService, CasinoRollback, body)
// clang-format on
{
  const auto legs = ledger_service::casinoLegs(body->targets());
  if (!legs.missing.empty())
    return HttpResult<Receipt>(Pistache::Http::Code::Unprocessable_Entity, "rollback target not posted: " + legs.missing);
  const ledger::templates::casino::RollbackArgs rollback{ .player         = body->player().value(),
                                                          .unit           = ledger_service::unitOf(body->currency()),
                                                          .aggregator     = body->aggregator().value(),
                                                          .roundId        = body->round().value(),
                                                          .aggregatorTxId = body->tx().value(),
                                                          .bonusId        = body->bonus(),
                                                          .targetTxIds    = body->targets(),
                                                          .legs           = legs.legs };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::casino::rollback(ledger_service::meta(body->reason()), rollback)));
}
