#include "logic/operations/payments/DebtRepayment.hpp"

#include "logic/core/AsCents.hpp"
#include "logic/operations/Transfers.hpp"

#include <algorithm>

namespace ledger::operations::payments
{

Cents getDebt(const BalanceView& balances, const Account& debtAccount) noexcept
{
  return std::max(asCents(0), asCents(-balances.getBalance(debtAccount)));
}

Plan creditRepayingDebt(
  const BalanceView& balances, const Account& fromAccount, const Account& debtAccount, const Account& availableAccount, const PositiveCents& amount) noexcept
{
  const Cents repay = std::min(asCents(amount), getDebt(balances, debtAccount));
  return moves({transferIfAny(fromAccount, debtAccount, repay), transferIfAny(fromAccount, availableAccount, asCents(amount - repay))});
}

} // namespace ledger::operations::payments
