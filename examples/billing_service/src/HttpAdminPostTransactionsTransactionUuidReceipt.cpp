#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostTransactionsTransactionUuidReceipt.hpp"

#include "billing/transactions/Receipts.hpp"
#include "generated/cpp/enums/FailureKind.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /transactions/{transaction_uuid}/receipt on `admin` (today's POST /private/transactions/:id/receipt): the fiscal
// processor names a payment's receipt.

BOXPP_HTTP(BillingService, TransactionPath, query, ReceiptSet, body)
{
  // TODO(billing): the body repeats the payment's uuid and the endpoint declares no 400 (docs/requests/deposit-core.md):
  // a body naming another payment than the path is answered as no such payment.
  if (query->transaction_uuid().value() != body->transaction_uuid().value())
  {
    return Result::notFound("transaction_uuid " + body->transaction_uuid().value() + " in the body is not the path's " + query->transaction_uuid().value());
  }
  const std::optional<Failure> failed = billing::transactions::setReceipt(billing_service::app(), query->transaction_uuid(), body->receipt_id());
  if (!failed)
  {
    return Result::ok();
  }
  return failed->kind() == billing_api::FailureKind::NotFound ? Result::notFound(failed->description(), failed->code())
                                                              : billing_service::answerUnavailable<Result>(*failed);
}
