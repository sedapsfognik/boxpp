#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetPlayersPlayerIdDepositsNet.hpp"

#include "billing/catalog/NetDeposits.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /players/{player_id}/deposits/net on `public` (today's GET /public/deposit/net).

BOXPP_HTTP(BillingService, NetDepositQuery, query)
{
  const billing::Outcome<NetDeposit> net = billing::catalog::netDeposit(billing_service::app(), *query);
  return net.ok() ? Result::ok(*net.value) : billing_service::answerUnavailable<Result>(*net.failure);
}
