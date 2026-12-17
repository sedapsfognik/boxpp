#include "logic/operations/other/BurnAll.hpp"

#include "logic/core/Plans.hpp"
#include "logic/operations/Transfers.hpp"

namespace ledger::operations::other
{

Planner burnAll(const Account& heldAccount, const Account& chipIssuerAccount) noexcept
{
  return [heldAccount, chipIssuerAccount](const BalanceView& balances) noexcept
  {
    const Cents chips = balances.balance(heldAccount);
    return chips > 0 ? moves({operations::transferIfAny(heldAccount, chipIssuerAccount, chips)}, {heldAccount}) : planned({});
  };
}

} // namespace ledger::operations::other
