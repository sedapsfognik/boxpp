#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalRequest.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawal/request on the `admin` server: WithdrawalRequested. Available → pending withdrawal.
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.

namespace
{
Receipt post(const WithdrawalRequested& body) noexcept
{
  const ledger::templates::withdrawal::Args withdrawal{
    .player          = body.player_id().value(),
    .funds           = ledger_service::fundsOf(*body.funds()),
    .provider        = ledger_service::providerRef(body.provider()),
    .transactionUuid = body.transaction_id().value(),
    .providerTxId    = ledger_service::textOf(body.provider_tx_id()),
    .bonusForfeiture = ledger_service::fundsOf(body.bonus_forfeiture()),
  };
  return ledger_service::answer(
    ledger::templates::withdrawal::requested(ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalRequestByPlayer), withdrawal));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalRequested, items)
{
  return ledger_service::each<Result>(items, post);
}
