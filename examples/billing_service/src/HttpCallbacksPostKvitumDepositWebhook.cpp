#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostKvitumDepositWebhook.hpp"

#include "billing/providers/kvitum/KvitumWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /kvitum/deposit_webhook on `callbacks` (today's POST /public/kvitum/deposit_webhook): Kvitum's form
// callback, read as received so its signature is checked over the exact values.
// TODO(boxpp): Kvitum wants the plain text OK (no quotes or braces, DepositAPI.cpp:1115-1116); boxpp answers
// only JSON or nothing, so this is 200 with no body. A text response would restore today's answer.
// TODO(billing): today a failure answered 400 with the bare message as a JSON string, or 500 with
// {"error":{"code":0,…}}; here it is boxpp's Error (400, or 503 for what was a 500).

BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::kvitum::depositWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
