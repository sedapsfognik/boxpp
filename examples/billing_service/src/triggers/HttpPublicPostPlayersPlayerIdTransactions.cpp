#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdTransactions.hpp"

#include "service/BillingService.hpp"

// POST /players/{player_id}/transactions on `public` (today's POST /public/transactions): a page of the player's payments.

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query, TransactionSearch body)
{
  return Result::of(service.getTransactions(query->player_id(), *body));
}
