#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetPlayersPlayerIdPsps.hpp"

#include "service/BillingService.hpp"

// GET /players/{player_id}/psps on `public` (today's GET /public/psps): the cashier.

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query)
{
  return Result::of(service.getCashierPsps(query->player_id()));
}
