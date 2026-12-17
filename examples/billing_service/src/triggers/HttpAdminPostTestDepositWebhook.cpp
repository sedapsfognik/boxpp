#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostTestDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /test/deposit_webhook on `admin` (today's POST /public/testpp/deposit_webhook): the Test provider's
// deposit callback, which approves (crediting the body's funds), declines or queues a Test deposit.
// TODO(billing): review — changed from today: public and unauthenticated today (bug B1: anyone could credit
// any amount), here behind the admin server's API key. Today: AccountAPI.cpp:1142, TestsPspAPI.cpp:255-275.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::Test, request));
}
