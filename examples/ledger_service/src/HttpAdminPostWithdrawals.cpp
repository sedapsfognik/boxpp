#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawals.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawals on the `admin` server — the player asks to withdraw: available → pending withdrawal.
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.

BOXPP_HTTP(LedgerService, Withdrawal, body)
{
  const ledger::templates::payments::WithdrawalArgs withdrawal{
    .player          = body->player().value(),
    .funds           = ledger_service::fundsOf(*body->funds()),
    .provider        = ledger_service::providerRef(body->provider()),
    .transactionUuid = body->transaction().value(),
    .bonusForfeiture = ledger_service::fundsOf(body->bonus_forfeiture()),
  };
  return ledger_service::answer(
    ledger::templates::payments::withdrawalRequest(ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalRequestByPlayer), withdrawal));
}
