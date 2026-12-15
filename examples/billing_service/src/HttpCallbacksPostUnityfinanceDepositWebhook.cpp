#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostUnityfinanceDepositWebhook.hpp"

#include "billing/providers/unityfinance/UnityFinanceWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /unityfinance/deposit_webhook on `callbacks` (today's POST /public/unityfinance/deposit_webhook): UnityFinance's
// form webhook, read as received so its signature is checked over the values as today's code decodes them.
// TODO(billing): today a failure answered 400 with the bare message as a JSON string, or 500 with
// {"error":{"code":0,…}}; here it is boxpp's Error (400, or 503 for what was a 500).

BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::unityfinance::depositWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
