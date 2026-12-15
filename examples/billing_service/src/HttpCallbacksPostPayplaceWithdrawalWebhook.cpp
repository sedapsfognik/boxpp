#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostPayplaceWithdrawalWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "src/glue/ReceiveWebhook.hpp"

// POST /payplace/withdrawal_webhook on `callbacks` (today's POST /public/payplace/withdrawal_webhook): a payout's
// status, its x-signature checked over the body as received.
// TODO(billing): today a success answers 200 `{}`, a refusal 400 and an error 500 with today's detailed JSON; here 200
// with no body and boxpp's Error (an Internal failure answers 503). Today: WithdrawalAPI.cpp:2144-2225.
BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  return billing_service::receiveWithdrawalWebhook<Result>(billing_api::PspId::PayplaceIban, request);
}
