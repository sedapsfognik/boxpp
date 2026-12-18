#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostUnityfinanceDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /unityfinance/deposit_webhook on `callbacks` (today's POST /public/unityfinance/deposit_webhook): UnityFinance's
// form webhook, read as received so its signature is checked over the values as today's code decodes them.
// TODO(billing): today a failure answered 400 with the bare message as a JSON string, or 500 with
// {"error":{"code":0,…}}; here it is boxpp's Error (400, or boxpp's 500 for what was a 500).

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::UnityFinance, request));
}
