#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostTransactionsTransactionUuidReceipt.hpp"

#include "billing/transactions/Receipts.hpp"
#include "generated/cpp/enums/BillingFailureKind.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /transactions/{transaction_uuid}/receipt on `admin` (today's POST /private/transactions/:id/receipt): the fiscal
// processor names a payment's receipt.

BOXPP_HTTP(BillingService, TransactionPath query, ReceiptSet body)
{
  const std::optional<BillingFailure> failed = billing::transactions::setReceipt(billing_service::app(), query->transaction_uuid(), body->receipt_id());
  if (!failed)
  {
    return Result::ok();
  }
  return failed->kind() == billing_api::BillingFailureKind::NotFound ? Result::notFound(failed->description(), failed->code())
                                                                     : billing_service::answerUnavailable<Result>(*failed);
}
