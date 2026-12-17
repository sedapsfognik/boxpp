#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostPlayersPlayerIdDeposits.hpp"

#include "service/BillingService.hpp"

// POST /players/{player_id}/deposits on `admin`: a deposit on a player's behalf; is_bot skips the limits (today's
// POST /public/deposit with is_bot, DA:344-381).

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query, DepositRequest body)
{
  return Result::of(service.requestDepositByStaff(query->player_id(), *body));
}
