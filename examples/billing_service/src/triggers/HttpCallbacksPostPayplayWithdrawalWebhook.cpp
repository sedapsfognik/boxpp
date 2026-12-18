#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostPayplayWithdrawalWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /payplay/withdrawal_webhook on `callbacks` (today's POST /public/payplay/withdrawal_webhook):
// Payplay's payout callback, its Signature header checked over the body as received.
// TODO(billing): today a success answers 200 with the body `null`, a 400 {"error":{"code","description"}}
// and a 500 its detailed JSON; here 200 with no body and boxpp's Error (an Internal failure is boxpp's 500, its text logged).
// Today: WithdrawalAPI.cpp:2042-2086.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.withdrawalWebhook(billing_api::PspId::Payplay, request));
}
