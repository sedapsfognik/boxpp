#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalReturn.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawal/return on the `admin` server: WithdrawalReturned. Cancelled or declined: pending →
// available. The body says why (WithdrawalCancelByPlayer, WithdrawalWebhookDeclineByPp, ...).

namespace
{
Receipt post(const WithdrawalReturned& body) noexcept
{
  const ledger::templates::withdrawal::Args withdrawal{
    .player          = body.player_id().value(),
    .funds           = ledger_service::fundsOf(*body.funds()),
    .provider        = ledger_service::providerRef(body.provider()),
    .transactionUuid = body.transaction_id().value(),
    .providerTxId    = ledger_service::textOf(body.provider_tx_id()),
  };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::withdrawal::returned(ledger_service::meta(body.reason()), withdrawal)));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalReturned, items)
{
  return ledger_service::each<Result>(items, post);
}
