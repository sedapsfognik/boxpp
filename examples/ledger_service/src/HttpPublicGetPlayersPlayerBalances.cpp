#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerBalances.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/chart.h"

#include <exception>
#include <vector>

using boxpp::HttpResult;

// GET /players/{player}/balances on the `public` server. The path's player has already been
// validated as a PlayerId (a positive integer) — anything else was answered with 400.

// clang-format off
BOXPP_HTTP(LedgerService, PlayerRef, query)
// clang-format on
{
  try
  {
    const auto player = query->player().value();
    std::vector<AccountBalance> accounts;
    for (const auto& a : ledger_service::engine().balancesOf(ledger::chart::owner::Player, player))
    {
      auto made = AccountBalanceValidator::create(ledger_service::accountLabel(a.key), ledger_service::accountTypeCode(a.key.type), a.balance, a.open);
      if (made.model)
        accounts.push_back(*made.model);
    }
    return HttpResult<PlayerBalances>(PlayerBalancesValidator::create(player, accounts));
  }
  catch (const std::exception& e)
  {
    return HttpResult<PlayerBalances>(Pistache::Http::Code::Service_Unavailable, std::string("the ledger's database failed: ") + e.what());
  }
}
