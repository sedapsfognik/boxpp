#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositRelease.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/deposit/release on the `admin` server - release a deposit reservation no bonus took.
// CasinoDepositReleased: player_bonus_deposit(deposit) → available, closed.

namespace
{
Receipt post(const CasinoDepositReleased& body) noexcept
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::casino::depositReleased(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoDepositReleased),
                                                                             body.player_id().value(),
                                                                             ledger_service::unitOf(*body.money_config()),
                                                                             body.deposit_id().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoDepositReleased, items)
{
  return ledger_service::each<Result>(items, post);
}
