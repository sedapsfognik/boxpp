#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositReserve.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/deposit/reserve on the `admin` server - reserve a qualifying deposit for a casino bonus.
// CasinoDepositReserved: available → player_bonus_deposit(deposit).

namespace
{
Receipt post(const CasinoDepositReserved& body) noexcept
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::casino::depositReserved(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoDepositReserved),
                                                                             body.player_id().value(),
                                                                             body.deposit_id().value(),
                                                                             ledger_service::fundsOf(*body.funds()))));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoDepositReserved, items)
{
  return ledger_service::each<Result>(items, post);
}
