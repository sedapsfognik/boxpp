#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalReturn.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawal/return on the `admin` server: WithdrawalReturned. Cancelled or declined: pending →
// available. The body says why (WithdrawalCancelByPlayer, WithdrawalWebhookDeclineByPp, ...).

namespace
{
Receipt post(const WithdrawalReturned& body) noexcept
{
  return ledger_service::answer(ledger::templates::withdrawal::returned(ledger_service::meta(body.reason_id()), body));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalReturned, items)
{
  return ledger_service::each<Result>(items, post);
}
