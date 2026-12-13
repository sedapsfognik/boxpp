#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositRelease.hpp"

#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "src/Ledger.hpp"

// POST /casino/deposit/release on the `admin` server - release a deposit reservation no bonus took.
// CasinoDepositReleased: player_bonus_deposit(deposit) → available, closed.

namespace
{
Receipt post(const CasinoDepositReleased& body) noexcept
{
  return ledger_service::answer(ledger::templates::casino::depositReleased(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoDepositReleased, items)
{
  return ledger_service::each<Result>(items, post);
}
