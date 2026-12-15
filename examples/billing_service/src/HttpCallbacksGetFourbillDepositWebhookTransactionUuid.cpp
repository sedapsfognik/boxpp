#include "generated/cpp/service/BillingService/endpoints/HttpCallbacksGetFourbillDepositWebhookTransactionUuid.hpp"

#include "billing/providers/fourbill/FourBillDepositWebhook.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /fourbill/deposit_webhook/{transaction_uuid} on `callbacks` (today's GET
// /public/fourbill/deposit_webhook/:external_transaction_id, DepositAPI.cpp:1387-1480): 4bill nudges us with
// our own uuid and nothing else; billing asks 4bill for the status. No signature to check: the answer that
// counts is 4bill's to our authenticated find. TODO(billing): only GET is routed, as today (bug 20).
// TODO(billing): today a 500 is generic; here an Internal failure answers 503 with its text.

BOXPP_HTTP(BillingService, boxpp::HttpRequest request, TransactionPath query)
{
  const std::optional<BillingFailure> failed = billing::providers::fourbill::depositWebhook(billing_service::app(), query->transaction_uuid());
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
