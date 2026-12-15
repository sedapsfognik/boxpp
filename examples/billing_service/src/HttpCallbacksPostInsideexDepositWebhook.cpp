#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostInsideexDepositWebhook.hpp"

#include "billing/providers/insideex/InsideExWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>

// POST /insideex/deposit_webhook on `callbacks` (today's POST /public/insideex/deposit_webhook):
// InsideEx's deposit callback, its envelope and signature checked over the body as received.
// TODO(billing): today a 400 carries the message as a bare JSON string and a 500 is the generic
// {"error":{"code":0,…}}; here both are boxpp's Error (an Internal failure answers 503). Today:
// DepositAPI.cpp:1618-1629.
BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::insideex::depositWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
