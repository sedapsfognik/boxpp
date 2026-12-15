#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdWithdrawalsCancel.hpp"

#include "billing/withdrawals/CancelByPlayer.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /players/{player_id}/withdrawals/cancel on `public` (today's POST /public/cancel_withdrawal): the
// player cancels a withdrawal still waiting for approval; the money returns.

BOXPP_HTTP(BillingService, PlayerPath query, WithdrawalCancelByPlayer body)
{
  const std::optional<BillingFailure> failed = billing::withdrawals::cancelWithdrawalByPlayer(billing_service::app(), query->player_id(), *body);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
