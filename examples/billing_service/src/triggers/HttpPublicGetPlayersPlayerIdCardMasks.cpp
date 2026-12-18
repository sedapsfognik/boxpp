#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetPlayersPlayerIdCardMasks.hpp"

#include "service/BillingService.hpp"

// GET /players/{player_id}/card_masks on `public` (today's GET /public/player_card_masks).

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query)
{
  return Result::of(service.getCardMasks(query->player_id()));
}
