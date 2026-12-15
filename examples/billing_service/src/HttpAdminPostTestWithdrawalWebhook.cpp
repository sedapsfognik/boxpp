#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostTestWithdrawalWebhook.hpp"

#include "billing/providers/test/TestWebhooks.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /test/withdrawal_webhook on `admin` (today's POST /public/testpp/withdrawal_webhook): the Test
// provider's withdrawal callback, which pays out, declines (returning the body's funds) or queues a withdrawal.
// TODO(billing): review — changed from today: public and unauthenticated today (bug 10.1: anyone could return
// any amount to their available balance), here behind the admin server's API key.
// Today: AccountAPI.cpp:1172, TestsPaymentProviderAPI.cpp:454-611.

BOXPP_HTTP(BillingService, TestWithdrawalWebhook body)
{
  const std::optional<BillingFailure> failed = billing::providers::test::withdrawalWebhook(billing_service::app(), *body);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
