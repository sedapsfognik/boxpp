#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDeposits.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /deposits on the `admin` server: the provider approved a deposit. The body is a validated
// Deposit (a positive amount, a known currency and provider, a UUID transaction). The template moves
// the money from the provider's clearing account to the player — repaying any debt first — and the
// transaction plus state are the idempotency key, so a repeated webhook is AlreadyPosted.

BOXPP_HTTP(LedgerService, Deposit, body)
{
  const ledger::templates::payments::DepositArgs deposit{
    .player          = body->player().value(),
    .funds           = ledger_service::fundsOf(*body->funds()),
    .provider        = ledger_service::providerRef(body->provider()),
    .transactionUuid = body->transaction().value(),
  };
  return ledger_service::answer(
    ledger::templates::payments::depositApprove(ledger_service::meta(ledger_api::UpdateBalanceReason::DepositApproveByPp), deposit));
}
