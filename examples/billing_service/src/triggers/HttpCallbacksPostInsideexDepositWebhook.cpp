#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostInsideexDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /insideex/deposit_webhook on `callbacks` (today's POST /public/insideex/deposit_webhook):
// InsideEx's deposit callback, its envelope and signature checked over the body as received.
// TODO(billing): today a 400 carries the message as a bare JSON string and a 500 is the generic
// {"error":{"code":0,…}}; here both are boxpp's Error (an Internal failure is boxpp's 500, its text logged). Today:
// DepositAPI.cpp:1618-1629.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::InsideEx, request));
}
