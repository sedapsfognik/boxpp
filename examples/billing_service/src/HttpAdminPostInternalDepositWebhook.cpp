#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostInternalDepositWebhook.hpp"

#include "billing/providers/house/InternalWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /internal/deposit_webhook on `admin` (today's POST /public/internal/deposit_webhook): staff approve an
// Internal deposit by its uuid.
// TODO(billing): review — changed from today: public and unauthenticated today (bug B2: anyone could approve any
// deposit at LinkGenerated), here behind the admin server's API key. Today: AccountAPI.cpp:1145, DepositAPI.cpp:1042-1109.
// TODO(billing): review — changed from today: today's body {"transaction_uuid": …} comes wrapped as
// {"body": {"transaction_uuid": …}} (the spec's InternalDepositWebhook; docs/requests/test-internal-providers.md).
// Its failures answer 400 with today's text and no code, as today; today's 500 for an unknown result type can't happen.

BOXPP_HTTP(BillingService, InternalDepositWebhook body)
{
  const std::optional<BillingFailure> failed = billing::providers::house::depositWebhook(billing_service::app(), *body);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
