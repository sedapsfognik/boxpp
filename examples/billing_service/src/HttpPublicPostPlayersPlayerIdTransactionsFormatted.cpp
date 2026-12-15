#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdTransactionsFormatted.hpp"

#include "billing/transactions/TransactionHistory.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /players/{player_id}/transactions/formatted on `public` (today's POST /public/transactions/formatted): the CSV report.

BOXPP_HTTP(BillingService, PlayerPath query, TransactionSearch body)
{
  const billing::Outcome<TransactionReport> report = billing::transactions::transactionReport(billing_service::app(), query->player_id(), *body);
  return report.ok() ? Result::ok(*report.value) : billing_service::answerFailure<Result>(*report.failure);
}
