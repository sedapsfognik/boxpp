#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositsReserve.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/casino.h"

// POST /casino/deposits/reserve on the `admin` server - reserve a qualifying deposit for a casino bonus.
// CasinoDepositReserve: available → player_restricted(deposit).

// clang-format off
BOXPP_HTTP(LedgerService, CasinoDepositReserve, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::casino::wallet::reserveDeposit(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoDepositReserve), body->player().value(),
      ledger_service::unitOf(body->currency()), body->deposit().value(), body->amount().value())));
}
