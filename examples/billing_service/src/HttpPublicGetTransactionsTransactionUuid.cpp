#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetTransactionsTransactionUuid.hpp"

#include "billing/transactions/TransactionReads.hpp"
#include "generated/cpp/enums/BillingFailureKind.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /transactions/{transaction_uuid} on `public` (today's POST /public/transaction): a payment at its latest status.

BOXPP_HTTP(BillingService, TransactionPath query)
{
  const billing::Outcome<TransactionView> found = billing::transactions::transaction(billing_service::app(), query->transaction_uuid());
  if (found.ok())
  {
    return Result::ok(*found.value);
  }
  return found.failure->kind() == billing_api::BillingFailureKind::NotFound ? Result::notFound(found.failure->description(), found.failure->code())
                                                                            : billing_service::answerUnavailable<Result>(*found.failure);
}
