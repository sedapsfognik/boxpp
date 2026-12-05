#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositsRelease.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/casino.h"

// POST /casino/deposits/release on the `admin` server - release a deposit reservation no bonus took.
// CasinoDepositRelease: player_restricted(deposit) → available, closed.

// clang-format off
BOXPP_HTTP(LedgerService, CasinoDepositRelease, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::casino::wallet::releaseDeposit(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoDepositRelease), body->player().value(),
      ledger_service::unitOf(body->currency()), body->deposit().value())));
}
