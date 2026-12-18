#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostPayplaceDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /payplace/deposit_webhook on `callbacks` (today's POST /public/payplace/deposit_webhook): an IBAN, card or
// Apple/Google Pay invoice's status, its x-signature checked over the body as received.
// TODO(billing): today a refusal answers 400 with the description as a bare string, and any other error 500
// {"error":{"code":0,"description":"internal error"}}; here boxpp's Error (an Internal failure is boxpp's 500, its text logged).
// Today: DepositAPI.cpp:1907-1919.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::PayplaceIban, request));
}
