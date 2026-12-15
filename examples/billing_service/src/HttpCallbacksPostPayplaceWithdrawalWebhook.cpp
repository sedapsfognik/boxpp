#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostPayplaceWithdrawalWebhook.hpp"

#include "billing/providers/payplace/PayplaceWithdrawalWebhook.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>

// POST /payplace/withdrawal_webhook on `callbacks` (today's POST /public/payplace/withdrawal_webhook): a payout's
// status, its x-signature checked over the body as received.
// TODO(billing): today a success answers 200 `{}`, a refusal 400 and an error 500 with today's detailed JSON; here 200
// with no body and boxpp's Error (an Internal failure answers 503). Today: WithdrawalAPI.cpp:2144-2225.
BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  const std::optional<BillingFailure> failed = billing::providers::payplace::withdrawalWebhook(billing_service::app(), request);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
