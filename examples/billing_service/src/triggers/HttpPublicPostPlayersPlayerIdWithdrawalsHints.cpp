#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdWithdrawalsHints.hpp"

#include "service/BillingService.hpp"

// POST /players/{player_id}/withdrawals/hints on `public` (today's POST /public/withdrawal/hints): what
// the player may withdraw and where.

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query, WithdrawalHintsRequest body)
{
  return Result::of(service.getWithdrawalHints(query->player_id(), *body));
}
