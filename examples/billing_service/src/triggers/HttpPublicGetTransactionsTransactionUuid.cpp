#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetTransactionsTransactionUuid.hpp"

#include "service/BillingService.hpp"

// GET /transactions/{transaction_uuid} on `public` (today's POST /public/transaction): a payment at its latest status.

BOXPP_HTTP(BillingService, BillingService& service, TransactionPath query)
{
  return Result::of(service.getTransaction(query->transaction_uuid()));
}
