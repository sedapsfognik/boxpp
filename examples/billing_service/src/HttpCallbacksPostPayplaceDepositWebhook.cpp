#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostPayplaceDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "src/glue/ReceiveWebhook.hpp"

// POST /payplace/deposit_webhook on `callbacks` (today's POST /public/payplace/deposit_webhook): an IBAN, card or
// Apple/Google Pay invoice's status, its x-signature checked over the body as received.
// TODO(billing): today a refusal answers 400 with the description as a bare string, and any other error 500
// {"error":{"code":0,"description":"internal error"}}; here boxpp's Error (an Internal failure answers 503).
// Today: DepositAPI.cpp:1907-1919.
BOXPP_HTTP(BillingService, boxpp::HttpRequest request)
{
  return billing_service::receiveDepositWebhook<Result>(billing_api::PspId::PayplaceIban, request);
}
