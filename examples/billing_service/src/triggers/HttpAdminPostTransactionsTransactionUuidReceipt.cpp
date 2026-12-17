#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostTransactionsTransactionUuidReceipt.hpp"

#include "service/BillingService.hpp"

// POST /transactions/{transaction_uuid}/receipt on `admin` (today's POST /private/transactions/:id/receipt): the fiscal
// processor names a payment's receipt.

BOXPP_HTTP(BillingService, BillingService& service, TransactionPath query, ReceiptSet body)
{
  return Result::of(service.setReceipt(query->transaction_uuid(), body->receipt_id()));
}
