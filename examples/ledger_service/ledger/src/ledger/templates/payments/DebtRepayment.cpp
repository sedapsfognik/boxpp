#include "ledger/templates/payments/DebtRepayment.hpp"

#include "ledger/templates/Transfers.hpp"

#include <algorithm>

namespace ledger::templates::payments
{

Amount debtOf(const BalanceView& balances, const Account& debtAccount) noexcept
{
  return std::max<Amount>(0, -balances.balance(debtAccount));
}

Plan creditRepayingDebt(
  const BalanceView& balances, const Account& fromAccount, const Account& debtAccount, const Account& availableAccount, const PositiveCents& amount) noexcept
{
  const Amount repay = std::min<Amount>(amount.value(), debtOf(balances, debtAccount));
  return moves({transferIfAny(fromAccount, debtAccount, repay), transferIfAny(fromAccount, availableAccount, amount - repay)});
}

} // namespace ledger::templates::payments
