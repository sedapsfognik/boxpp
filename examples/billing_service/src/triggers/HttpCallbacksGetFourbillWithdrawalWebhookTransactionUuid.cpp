#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksGetFourbillWithdrawalWebhookTransactionUuid.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// GET /fourbill/withdrawal_webhook/{transaction_uuid} on `callbacks` (today's GET
// /public/fourbill/withdrawal_webhook/:external_transaction_id, WithdrawalAPI.cpp:1806-1925): 4bill nudges
// us with our uuid; billing asks 4bill for the payout's status. TODO(billing): today a success answers 200
// with the body `null` (fireOkResponse(json_t{})); `200: none` here answers an empty body.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.withdrawalWebhook(billing_api::PspId::FourBillPix, request));
}
