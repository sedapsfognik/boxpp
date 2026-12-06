#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalsReturned.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawals/returned on the `admin` server — cancelled or declined: pending → back to available.
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.
// The body says why it came back (WithdrawalCancelByPlayer, WithdrawalDeclineByPrm, …): that is the
// entry's reason.

BOXPP_HTTP(LedgerService, WithdrawalReturn, body)
{
  const ledger::templates::payments::WithdrawalArgs withdrawal{
    .player          = body->player().value(),
    .funds           = ledger_service::fundsOf(*body->funds()),
    .provider        = ledger_service::providerRef(body->provider()),
    .transactionUuid = body->transaction().value(),
  };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::payments::withdrawalReturn(ledger_service::meta(body->reason()), withdrawal)));
}
