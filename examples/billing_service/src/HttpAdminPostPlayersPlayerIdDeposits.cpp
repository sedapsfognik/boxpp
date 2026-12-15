#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostPlayersPlayerIdDeposits.hpp"

#include "billing/deposits/DepositRequests.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /players/{player_id}/deposits on `admin`: a deposit on a player's behalf; is_bot skips the limits (today's
// POST /public/deposit with is_bot, DA:344-381).

BOXPP_HTTP(BillingService, PlayerPath query, DepositRequest body)
{
  const billing::Outcome<DepositStarted> started = billing::deposits::requestDeposit(billing_service::app(), query->player_id(), *body, true);
  return started.ok() ? Result::ok(*started.value) : billing_service::answerFailure<Result>(*started.failure);
}
