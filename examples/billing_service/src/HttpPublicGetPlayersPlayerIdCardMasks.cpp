#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetPlayersPlayerIdCardMasks.hpp"

#include "billing/accounts/CardMasks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /players/{player_id}/card_masks on `public` (today's GET /public/player_card_masks).

BOXPP_HTTP(BillingService, PlayerPath, query)
{
  const billing::Outcome<CardMasks> masks = billing::accounts::cardMasks(billing_service::app(), query->player_id());
  return masks.ok() ? Result::ok(*masks.value) : billing_service::answerUnavailable<Result>(*masks.failure);
}
