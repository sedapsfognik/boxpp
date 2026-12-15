#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostInsideexWithdrawalWebhook.hpp"

#include "billing/providers/insideex/InsideExWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>

// POST /insideex/withdrawal_webhook on `callbacks` (today's POST /public/insideex/withdrawal_webhook):
// InsideEx's payout callback, its envelope and signature checked over the body as received.
// TODO(billing): today a success answers 200 with the body `null`, a 400 {"error":{"code","description"}}
// and a 500 its detailed JSON; here 200 with no body and boxpp's Error (an Internal failure answers 503).
// Today: WithdrawalAPI.cpp:1958-2008.
BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::insideex::withdrawalWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
