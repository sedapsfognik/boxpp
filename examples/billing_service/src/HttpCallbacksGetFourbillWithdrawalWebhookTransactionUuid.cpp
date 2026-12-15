#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksGetFourbillWithdrawalWebhookTransactionUuid.hpp"

#include "billing/providers/fourbill/FourBillWithdrawalWebhook.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /fourbill/withdrawal_webhook/{transaction_uuid} on `callbacks` (today's GET
// /public/fourbill/withdrawal_webhook/:external_transaction_id, WithdrawalAPI.cpp:1806-1925): 4bill nudges
// us with our uuid; billing asks 4bill for the payout's status. TODO(billing): today a success answers 200
// with the body `null` (fireOkResponse(json_t{})); `200: none` here answers an empty body.

BOXPP_HTTP(BillingService, boxpp::HttpRequest request, TransactionPath query)
{
  const std::optional<BillingFailure> failed = billing::providers::fourbill::withdrawalWebhook(billing_service::app(), query->transaction_uuid());
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
