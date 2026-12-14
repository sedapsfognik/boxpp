#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdCardsValidate.hpp"

#include "billing/accounts/CardValidations.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /players/{player_id}/cards/validate on `public` (today's POST /public/validate_card): GumBallPay's card whitelisting.

BOXPP_HTTP(BillingService, PlayerPath, query, CardValidation, body)
{
  if (query->player_id() != body->player_id())
  {
    return Result::badRequest("player_id " + std::to_string(body->player_id().value()) + " in the body is not the path's " +
                              std::to_string(query->player_id().value()));
  }
  const billing::Outcome<CardValidated> validated = billing::accounts::validateCard(billing_service::app(), *body);
  return validated.ok() ? Result::ok(*validated.value) : billing_service::answerFailure<Result>(*validated.failure);
}
