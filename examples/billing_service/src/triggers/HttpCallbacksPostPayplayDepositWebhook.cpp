#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostPayplayDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /payplay/deposit_webhook on `callbacks` (today's POST /public/payplay/deposit_webhook):
// Payplay's top-up callback, its Signature header checked over the body as received.
// TODO(billing): today a 400 carries the message as a bare JSON string and a 500 is the generic
// {"error":{"code":0,…}}; here both are boxpp's Error (an Internal failure is boxpp's 500, its text logged). Today:
// DepositAPI.cpp:1689-1700.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::Payplay, request));
}
