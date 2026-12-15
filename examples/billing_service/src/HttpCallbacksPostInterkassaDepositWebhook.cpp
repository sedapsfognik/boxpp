#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostInterkassaDepositWebhook.hpp"

#include "billing/providers/interkassa/InterkassaWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /interkassa/deposit_webhook on `callbacks` (today's POST /public/interkassa/deposit_webhook): Interkassa SCI's
// form webhook, read as received so its signature is checked over the values as today's code decodes them.
// TODO(billing): today a failure answered 400 with the bare message as a JSON string, or 500 with
// {"error":{"code":0,…}}; here it is boxpp's Error (400, or 503 for what was a 500).

BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::interkassa::depositWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
