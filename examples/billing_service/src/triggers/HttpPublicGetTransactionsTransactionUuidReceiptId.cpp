#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetTransactionsTransactionUuidReceiptId.hpp"

#include "service/BillingService.hpp"

// GET /transactions/{transaction_uuid}/receipt_id on `public` (today's GET /public/transactions/:id/receipt-id).

BOXPP_HTTP(BillingService, BillingService& service, TransactionPath query)
{
  return Result::of(service.getReceiptId(query->transaction_uuid()));
}
