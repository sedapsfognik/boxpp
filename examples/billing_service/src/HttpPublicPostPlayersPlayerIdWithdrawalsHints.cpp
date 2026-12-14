#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdWithdrawalsHints.hpp"

#include "billing/withdrawals/WithdrawalHintsFlow.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /players/{player_id}/withdrawals/hints on `public` (today's POST /public/withdrawal/hints): what
// the player may withdraw and where.

BOXPP_HTTP(BillingService, PlayerPath, query, WithdrawalHintsRequest, body)
{
  const billing::Outcome<WithdrawalHints> hints = billing::withdrawals::withdrawalHints(billing_service::app(), query->player_id(), *body);
  return hints.ok() ? Result::ok(*hints.value) : billing_service::answerFailure<Result>(*hints.failure);
}
