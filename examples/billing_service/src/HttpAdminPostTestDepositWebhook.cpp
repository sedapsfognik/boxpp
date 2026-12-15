#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostTestDepositWebhook.hpp"

#include "billing/providers/test/TestWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /test/deposit_webhook on `admin` (today's POST /public/testpp/deposit_webhook): the Test provider's
// deposit callback, which approves (crediting the body's funds), declines or queues a Test deposit.
// TODO(billing): review — changed from today: public and unauthenticated today (bug B1: anyone could credit
// any amount), here behind the admin server's API key. Today: AccountAPI.cpp:1142, TestsPaymentProviderAPI.cpp:255-275.

BOXPP_HTTP(BillingService, TestDepositWebhook body)
{
  const std::optional<BillingFailure> failed = billing::providers::test::depositWebhook(billing_service::app(), *body);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
