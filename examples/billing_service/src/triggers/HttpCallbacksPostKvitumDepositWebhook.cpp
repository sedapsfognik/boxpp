#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostKvitumDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /kvitum/deposit_webhook on `callbacks` (today's POST /public/kvitum/deposit_webhook): Kvitum's form
// callback, read as received so its signature is checked over the exact values.
// TODO(boxpp): Kvitum wants the plain text OK (no quotes or braces, DepositAPI.cpp:1115-1116); boxpp answers
// only JSON or nothing, so this is 200 with no body. A text response would restore today's answer.
// TODO(billing): today a failure answered 400 with the bare message as a JSON string, or 500 with
// {"error":{"code":0,…}}; here it is boxpp's Error (400, or boxpp's 500 for what was a 500).

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::Kvitum, request));
}
