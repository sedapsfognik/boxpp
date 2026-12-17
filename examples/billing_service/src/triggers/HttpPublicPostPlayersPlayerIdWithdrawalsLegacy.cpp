#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdWithdrawalsLegacy.hpp"

#include "service/BillingService.hpp"

// POST /players/{player_id}/withdrawals/legacy on `public` (today's POST /public/withdrawal): the legacy
// request, mandatory methods first; one withdrawal per method.

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query, WithdrawalRequestV1 body)
{
  return Result::of(service.requestWithdrawalLegacy(query->player_id(), *body));
}
