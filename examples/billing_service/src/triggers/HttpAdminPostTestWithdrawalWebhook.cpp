#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostTestWithdrawalWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /test/withdrawal_webhook on `admin` (today's POST /public/testpp/withdrawal_webhook): the Test
// provider's withdrawal callback, which pays out, declines (returning the body's funds) or queues a withdrawal.
// TODO(billing): review — changed from today: public and unauthenticated today (bug 10.1: anyone could return
// any amount to their available balance), here behind the admin server's API key.
// Today: AccountAPI.cpp:1172, TestsPspAPI.cpp:454-611.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.withdrawalWebhook(billing_api::PspId::Test, request));
}
