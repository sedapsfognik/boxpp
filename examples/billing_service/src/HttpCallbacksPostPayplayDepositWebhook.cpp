#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostPayplayDepositWebhook.hpp"

#include "billing/providers/payplay/PayplayWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>

// POST /payplay/deposit_webhook on `callbacks` (today's POST /public/payplay/deposit_webhook):
// Payplay's top-up callback, its Signature header checked over the body as received.
// TODO(billing): today a 400 carries the message as a bare JSON string and a 500 is the generic
// {"error":{"code":0,…}}; here both are boxpp's Error (an Internal failure answers 503). Today:
// DepositAPI.cpp:1689-1700.
BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::payplay::depositWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
