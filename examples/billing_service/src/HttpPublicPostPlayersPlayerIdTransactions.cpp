#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdTransactions.hpp"

#include "billing/transactions/TransactionHistory.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /players/{player_id}/transactions on `public` (today's POST /public/transactions): a page of the player's payments.

BOXPP_HTTP(BillingService, PlayerPath, query, TransactionSearch, body)
{
  if (query->player_id() != body->player_id())
  {
    return Result::badRequest("player_id " + std::to_string(body->player_id().value()) + " in the body is not the path's " +
                              std::to_string(query->player_id().value()));
  }
  const billing::Outcome<TransactionPage> page = billing::transactions::transactionPage(billing_service::app(), *body);
  return page.ok() ? Result::ok(*page.value) : billing_service::answerFailure<Result>(*page.failure);
}
