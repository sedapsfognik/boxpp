#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdDeposits.hpp"

#include "service/BillingService.hpp"

// POST /players/{player_id}/deposits on `public` (today's POST /public/deposit): starts a deposit. is_bot is not
// read here (billing/deposits/DepositRequests: bug B7).

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query, DepositRequest body)
{
  return Result::of(service.requestDeposit(query->player_id(), *body));
}
