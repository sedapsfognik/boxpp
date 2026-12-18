#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostInsideexWithdrawalWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /insideex/withdrawal_webhook on `callbacks` (today's POST /public/insideex/withdrawal_webhook):
// InsideEx's payout callback, its envelope and signature checked over the body as received.
// TODO(billing): today a success answers 200 with the body `null`, a 400 {"error":{"code","description"}}
// and a 500 its detailed JSON; here 200 with no body and boxpp's Error (an Internal failure is boxpp's 500, its text logged).
// Today: WithdrawalAPI.cpp:1958-2008.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.withdrawalWebhook(billing_api::PspId::InsideEx, request));
}
