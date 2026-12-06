#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalsPaid.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawals/paid on the `admin` server — the provider paid it out: pending → the provider (fee_to_house stays with the house).
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.

BOXPP_HTTP(LedgerService, Withdrawal, body)
{
  const ledger::templates::payments::WithdrawalArgs withdrawal{
    .player          = body->player().value(),
    .funds           = ledger_service::fundsOf(*body->funds()),
    .provider        = ledger_service::providerRef(body->provider()),
    .transactionUuid = body->transaction().value(),
    .feeToHouse      = ledger_service::fundsOf(body->fee_to_house()),
  };
  return ledger_service::answer(
    ledger::templates::payments::withdrawalPaid(ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalApproveByPp), withdrawal));
}
