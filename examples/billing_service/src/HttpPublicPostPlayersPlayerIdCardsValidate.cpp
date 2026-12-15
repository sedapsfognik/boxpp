#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdCardsValidate.hpp"

#include "billing/accounts/CardValidations.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /players/{player_id}/cards/validate on `public` (today's POST /public/validate_card): GumBallPay's card whitelisting.

BOXPP_HTTP(BillingService, PlayerPath query, CardValidation body)
{
  const billing::Outcome<CardValidated> validated = billing::accounts::validateCard(billing_service::app(), query->player_id(), *body);
  return validated.ok() ? Result::ok(*validated.value) : billing_service::answerFailure<Result>(*validated.failure);
}
