#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetTransactionsTransactionUuidReceiptId.hpp"

#include "billing/transactions/Receipts.hpp"
#include "generated/cpp/enums/BillingFailureKind.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /transactions/{transaction_uuid}/receipt_id on `public` (today's GET /public/transactions/:id/receipt-id).

BOXPP_HTTP(BillingService, TransactionPath query)
{
  const billing::Outcome<ReceiptRef> receipt = billing::transactions::receiptId(billing_service::app(), query->transaction_uuid());
  if (receipt.ok())
  {
    return Result::ok(*receipt.value);
  }
  return receipt.failure->kind() == billing_api::BillingFailureKind::NotFound ? Result::notFound(receipt.failure->description(), receipt.failure->code())
                                                                              : billing_service::answerUnavailable<Result>(*receipt.failure);
}
