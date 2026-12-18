#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostP2payDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /p2pay/deposit_webhook on `callbacks` (today's POST /public/p2pay/deposit_webhook): P2Pay's JSON
// webhook, read as received; its `data` text is what P2Pay signed.
// TODO(billing): today a failure answered 400 with the bare message as a JSON string, or 500 with
// {"error":{"code":0,…}}; here it is boxpp's Error (400, or boxpp's 500 for what was a 500).

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::P2Pay, request));
}
