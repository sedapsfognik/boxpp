#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositsRelease.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/deposits/release on the `admin` server - release a deposit reservation no bonus took.
// CasinoDepositRelease: player_restricted(deposit) → available, closed.

BOXPP_HTTP(LedgerService, CasinoDepositRelease, body)
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::casino::wallet::releaseDeposit(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoDepositRelease),
                                                                                    body->player().value(),
                                                                                    ledger_service::unitOf(*body->money_config()),
                                                                                    body->deposit().value())));
}
