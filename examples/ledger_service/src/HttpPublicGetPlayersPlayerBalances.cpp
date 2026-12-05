#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerBalances.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/chart.h"

#include <vector>

using boxpp::HttpResult;

// GET /players/{player}/balances on the `public` server. The path's player has already been
// validated as a PlayerId (a positive integer) — anything else was answered with 400.

// clang-format off
BOXPP_HTTP(LedgerService, PlayerRef, query)
// clang-format on
{
  const auto player = query->player().value();
  std::vector<AccountBalance> accounts;
  for (const auto& a : ledger_service::engine().balancesOf(ledger::chart::owner::Player, player))
  {
    const auto account = ledger_service::accountOf(a.key);
    if (!account)
      continue;
    if (auto made = AccountBalanceValidator::create(a.balance, a.open, account); made.model)
      accounts.push_back(*made.model);
  }
  return HttpResult<PlayerBalances>(PlayerBalancesValidator::create(player, accounts));
}
