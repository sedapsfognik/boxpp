#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositsReserve.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/deposits/reserve on the `admin` server - reserve a qualifying deposit for a casino bonus.
// CasinoDepositReserve: available → player_restricted(deposit).

BOXPP_HTTP(LedgerService, CasinoDepositReserve, body)
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::casino::wallet::reserveDeposit(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoDepositReserve),
                                                                                    body->player().value(),
                                                                                    body->deposit().value(),
                                                                                    ledger_service::fundsOf(*body->funds()))));
}
