#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksPostCastaPayDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /casta_pay/deposit_webhook on `callbacks` (today's POST /public/casta_pay/deposit_webhook): Monobank's
// invoice status for a MonoFop deposit, signed with X-Sign over the body as received.
// TODO(billing): today a refusal's body is the bare description string and every other failure a generic 500
// (DepositAPI.cpp:1373-1384); here a JSON Error with the failure's status.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::MonoFop, request));
}
