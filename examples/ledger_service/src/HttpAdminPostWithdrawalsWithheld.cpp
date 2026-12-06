#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalsWithheld.hpp"

#include "ledger/templates/payments.h"
#include "src/Ledger.hpp"

// POST /withdrawals/withheld on the `admin` server - pRM declined a withdrawal: pending → withheld.
// WithdrawalDeclineByPrm: still the player's money, neither playable nor withdrawable (terminal).

BOXPP_HTTP(LedgerService, WithdrawalReturn, body)
{
  const ledger::templates::payments::WithdrawalArgs withdrawal{
    .player          = body->player().value(),
    .funds           = ledger_service::fundsOf(*body->funds()),
    .provider        = ledger_service::providerRef(body->provider()),
    .transactionUuid = body->transaction().value(),
  };
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::payments::withdrawalWithhold(ledger_service::meta(body->reason()), withdrawal)));
}
