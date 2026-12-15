#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostCastaPayDepositWebhook.hpp"

#include "billing/providers/monofop/MonoFopWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /casta_pay/deposit_webhook on `callbacks` (today's POST /public/casta_pay/deposit_webhook): Monobank's
// invoice status for a MonoFop deposit, signed with X-Sign over the body as received.
// TODO(billing): today a refusal's body is the bare description string and every other failure a generic 500
// (DepositAPI.cpp:1373-1384); here a JSON Error, 400 or 503.

BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::monofop::depositWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
