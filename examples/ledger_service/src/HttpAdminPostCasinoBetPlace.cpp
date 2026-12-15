#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBetPlace.hpp"

#include "LedgerService.hpp"

// POST /casino/bet/place on the `admin` server - a casino stake: the player → the aggregator.
// CasinoBetPlaced (CasinoBet, CasinoWageringBet): available, or with a live bonus its deposit, then available, then held winnings → casino_aggregator_clearing.

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoBetPlaced items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::casinoBetPlaced));
}
