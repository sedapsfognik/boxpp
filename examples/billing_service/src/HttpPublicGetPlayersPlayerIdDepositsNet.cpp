#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetPlayersPlayerIdDepositsNet.hpp"

#include "BillingService.hpp"

// GET /players/{player_id}/deposits/net on `public` (today's GET /public/deposit/net).

BOXPP_HTTP(BillingService, BillingService& service, NetDepositQuery query)
{
  return Result::of(service.netDeposit(*query));
}
