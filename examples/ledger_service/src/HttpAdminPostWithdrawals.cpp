#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawals.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/payments.h"

// POST /withdrawals on the `admin` server — the player asks to withdraw: available → pending withdrawal.
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.

// clang-format off
BOXPP_HTTP(LedgerService, Withdrawal, body)
// clang-format on
{
  const ledger::templates::payments::WithdrawalArgs withdrawal{ .player          = body->player().value(),
                                                                .unit            = ledger_service::unitOf(body->currency()),
                                                                .provider        = ledger_service::providerRef(body->provider()),
                                                                .amount          = body->amount().value(),
                                                                .transactionUuid = body->transaction().value() };
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::payments::withdrawalRequest(ledger_service::meta(ledger_api::UpdateBalanceReason::WithdrawalRequestByPlayer), withdrawal)));
}
