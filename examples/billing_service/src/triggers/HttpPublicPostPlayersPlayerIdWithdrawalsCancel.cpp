#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdWithdrawalsCancel.hpp"

#include "service/BillingService.hpp"

// POST /players/{player_id}/withdrawals/cancel on `public` (today's POST /public/cancel_withdrawal): the
// player cancels a withdrawal still waiting for approval; the money returns.

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query, WithdrawalCancelByPlayer body)
{
  return Result::of(service.cancelWithdrawalByPlayer(query->player_id(), *body));
}
