#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetPlayersPlayerIdPaymentAccounts.hpp"

#include "service/BillingService.hpp"

// GET /players/{player_id}/payment_accounts on `public` (today's GET /public/player_payment_accounts).

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query)
{
  return Result::of(service.getPaymentAccounts(query->player_id()));
}
