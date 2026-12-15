#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostPayplaceDepositWebhook.hpp"

#include "billing/providers/payplace/PayplaceDepositWebhook.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>

// POST /payplace/deposit_webhook on `callbacks` (today's POST /public/payplace/deposit_webhook): an IBAN, card or
// Apple/Google Pay invoice's status, its x-signature checked over the body as received.
// TODO(billing): today a refusal answers 400 with the description as a bare string, and any other error 500
// {"error":{"code":0,"description":"internal error"}}; here boxpp's Error (an Internal failure answers 503).
// Today: DepositAPI.cpp:1907-1919.
BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::payplace::depositWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
