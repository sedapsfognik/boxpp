#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBetPlace.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bet/place on the `admin` server - a casino stake: the player → the aggregator.
// CasinoBetPlaced (CasinoBet, CasinoWageringBet): available, or with a live bonus its deposit, then available, then held winnings → casino_aggregator_clearing.

namespace
{
Receipt post(const CasinoBetPlaced& body) noexcept
{
  return ledger_service::answer(ledger::templates::casino::betPlaced(ledger_service::meta(body.reason_id()), body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBetPlaced, items)
{
  return ledger_service::each<Result>(items, post);
}
