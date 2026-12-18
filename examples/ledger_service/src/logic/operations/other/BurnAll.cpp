#include "logic/operations/other/BurnAll.hpp"

#include "logic/core/Plans.hpp"
#include "logic/operations/Transfers.hpp"

namespace ledger::operations::other
{

Planner burnAll(const Account& heldAccount, const Account& chipIssuerAccount) noexcept
{
  return [heldAccount, chipIssuerAccount](const BalanceView& balances) noexcept
  {
    const Cents balance = balances.getBalance(heldAccount);
    return balance > 0 ? moves({operations::transferIfAny(heldAccount, chipIssuerAccount, balance)}, {heldAccount}) : planned({});
  };
}

} // namespace ledger::operations::other
