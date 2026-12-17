#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdWithdrawals.hpp"

#include "service/BillingService.hpp"

// POST /players/{player_id}/withdrawals on `public` (today's POST /public/v2/request_withdrawal): the
// player asks to withdraw; the withdrawal's first row and uuid.

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query, WithdrawalRequest body)
{
  return Result::of(service.requestWithdrawal(query->player_id(), *body));
}
