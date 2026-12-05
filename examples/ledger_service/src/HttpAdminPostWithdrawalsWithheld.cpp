#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalsWithheld.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/payments.h"

// POST /withdrawals/withheld on the `admin` server - pRM declined a withdrawal: pending → withheld.
// WithdrawalDeclineByPrm: still the player's money, neither playable nor withdrawable (terminal).

// clang-format off
BOXPP_HTTP(LedgerService, WithdrawalReturn, body)
// clang-format on
{
  const ledger::templates::payments::WithdrawalArgs withdrawal{ .player          = body->player().value(),
                                                                .unit            = ledger_service::unitOf(body->currency()),
                                                                .provider        = ledger_service::providerRef(body->provider()),
                                                                .amount          = body->amount().value(),
                                                                .transactionUuid = body->transaction().value() };
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::payments::withdrawalWithhold(ledger_service::meta(body->reason()), withdrawal)));
}
