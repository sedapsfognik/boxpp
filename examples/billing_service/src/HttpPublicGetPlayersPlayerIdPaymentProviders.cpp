#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetPlayersPlayerIdPaymentProviders.hpp"

#include "billing/cashier/Cashier.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /players/{player_id}/payment_providers on `public` (today's GET /public/payment_providers): the cashier.

BOXPP_HTTP(BillingService, PlayerPath, query)
{
  const billing::Outcome<CashierProviders> listed = billing::cashier::cashierProviders(billing_service::app(), query->player_id());
  return listed.ok() ? Result::ok(*listed.value) : billing_service::answerUnavailable<Result>(*listed.failure);
}
