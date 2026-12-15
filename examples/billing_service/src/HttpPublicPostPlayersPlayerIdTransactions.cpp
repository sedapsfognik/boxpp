#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdTransactions.hpp"

#include "billing/transactions/TransactionHistory.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /players/{player_id}/transactions on `public` (today's POST /public/transactions): a page of the player's payments.

BOXPP_HTTP(BillingService, PlayerPath query, TransactionSearch body)
{
  const billing::Outcome<TransactionPage> page = billing::transactions::transactionPage(billing_service::app(), query->player_id(), *body);
  return page.ok() ? Result::ok(*page.value) : billing_service::answerFailure<Result>(*page.failure);
}
