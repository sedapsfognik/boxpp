#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositRelease.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/deposit/release on the `admin` server - release a deposit reservation no bonus took.
// CasinoDepositReleased: player_bonus_deposit(deposit) → available, closed.

BOXPP_HTTP(LedgerService, CasinoDepositReleased, body)
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::casino::depositReleased(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoDepositReleased),
                                                                             body->player().value(),
                                                                             ledger_service::unitOf(*body->money_config()),
                                                                             body->deposit().value())));
}
