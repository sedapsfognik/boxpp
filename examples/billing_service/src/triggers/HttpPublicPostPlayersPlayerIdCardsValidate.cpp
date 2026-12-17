#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdCardsValidate.hpp"

#include "service/BillingService.hpp"

// POST /players/{player_id}/cards/validate on `public` (today's POST /public/validate_card): GumBallPay's card whitelisting.

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query, CardValidation body)
{
  return Result::of(service.validateCard(query->player_id(), *body));
}
