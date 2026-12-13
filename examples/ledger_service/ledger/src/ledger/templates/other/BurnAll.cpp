#include "ledger/templates/other/BurnAll.hpp"

#include "ledger/core/Plans.hpp"
#include "ledger/templates/Transfers.hpp"

namespace ledger::templates::other
{

Planner burnAll(const Account& heldAccount, const Account& chipIssuerAccount) noexcept
{
  return [heldAccount, chipIssuerAccount](const BalanceView& balances) noexcept
  {
    const Amount chips = balances.balance(heldAccount);
    return chips > 0 ? moves({templates::transferIfAny(heldAccount, chipIssuerAccount, chips)}, {heldAccount}) : planned({});
  };
}

} // namespace ledger::templates::other
