#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdWithdrawals.hpp"

#include "billing/withdrawals/RequestWithdrawal.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /players/{player_id}/withdrawals on `public` (today's POST /public/v2/request_withdrawal): the
// player asks to withdraw; the withdrawal's first row and uuid.

BOXPP_HTTP(BillingService, PlayerPath, query, WithdrawalRequest, body)
{
  const billing::Outcome<WithdrawalStarted> started = billing::withdrawals::requestWithdrawal(billing_service::app(), query->player_id(), *body);
  return started.ok() ? Result::ok(*started.value) : billing_service::answerFailure<Result>(*started.failure);
}
