#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalsReturned.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/payments.h"

// POST /withdrawals/returned on the `admin` server — cancelled or declined: pending → back to available.
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.
// The body says why it came back (WithdrawalCancelByPlayer, WithdrawalDeclineByPrm, …): that is the
// entry's reason.

// clang-format off
BOXPP_HTTP(LedgerService, WithdrawalReturn, body)
// clang-format on
{
  const ledger::templates::payments::WithdrawalArgs withdrawal{ .player          = body->player().value(),
                                                                .unit            = ledger_service::unitOf(body->currency()),
                                                                .provider        = ledger_service::providerRef(body->provider()),
                                                                .amount          = body->amount().value(),
                                                                .transactionUuid = body->transaction().value() };
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::payments::withdrawalReturn(ledger_service::meta(body->reason()), withdrawal)));
}
