#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetPlayersPlayerIdPsps.hpp"

#include "billing/cashier/Cashier.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /players/{player_id}/psps on `public` (today's GET /public/psps): the cashier.

BOXPP_HTTP(BillingService, PlayerPath query)
{
  const billing::Outcome<CashierPsps> listed = billing::cashier::cashierPsps(billing_service::app(), query->player_id());
  return listed.ok() ? Result::ok(*listed.value) : billing_service::answerUnavailable<Result>(*listed.failure);
}
