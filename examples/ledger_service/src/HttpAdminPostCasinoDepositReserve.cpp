#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositReserve.hpp"

#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "src/Ledger.hpp"

// POST /casino/deposit/reserve on the `admin` server - reserve a qualifying deposit for a casino bonus.
// CasinoDepositReserved: available → player_bonus_deposit(deposit).

namespace
{
Receipt post(const CasinoDepositReserved& body) noexcept
{
  return ledger_service::answer(ledger::templates::casino::depositReserved(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoDepositReserved, items)
{
  return ledger_service::each<Result>(items, post);
}
