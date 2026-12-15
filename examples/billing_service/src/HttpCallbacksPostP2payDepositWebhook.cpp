#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostP2payDepositWebhook.hpp"

#include "billing/providers/p2pay/P2PayWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /p2pay/deposit_webhook on `callbacks` (today's POST /public/p2pay/deposit_webhook): P2Pay's JSON
// webhook, read as received; its `data` text is what P2Pay signed.
// TODO(billing): today a failure answered 400 with the bare message as a JSON string, or 500 with
// {"error":{"code":0,…}}; here it is boxpp's Error (400, or 503 for what was a 500).

BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::p2pay::depositWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
