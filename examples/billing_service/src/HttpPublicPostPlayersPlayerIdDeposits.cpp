#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdDeposits.hpp"

#include "billing/deposits/DepositRequests.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /players/{player_id}/deposits on `public` (today's POST /public/deposit): starts a deposit. is_bot is not
// read here (billing/deposits/DepositRequests: bug B7).

BOXPP_HTTP(BillingService, PlayerPath, query, DepositRequest, body)
{
  if (query->player_id() != body->player_id())
  {
    return Result::badRequest("player_id " + std::to_string(body->player_id().value()) + " in the body is not the path's " +
                              std::to_string(query->player_id().value()));
  }
  const billing::Outcome<DepositStarted> started = billing::deposits::requestDeposit(billing_service::app(), *body, false);
  return started.ok() ? Result::ok(*started.value) : billing_service::answerFailure<Result>(*started.failure);
}
