#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdWithdrawalsLegacy.hpp"

#include "billing/withdrawals/RequestWithdrawalLegacy.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /players/{player_id}/withdrawals/legacy on `public` (today's POST /public/withdrawal): the legacy
// request, mandatory methods first; one withdrawal per method.

BOXPP_HTTP(BillingService, PlayerPath, query, WithdrawalRequestV1, body)
{
  const billing::Outcome<WithdrawalsStarted> started = billing::withdrawals::requestWithdrawalLegacy(billing_service::app(), query->player_id(), *body);
  return started.ok() ? Result::ok(*started.value) : billing_service::answerFailure<Result>(*started.failure);
}
