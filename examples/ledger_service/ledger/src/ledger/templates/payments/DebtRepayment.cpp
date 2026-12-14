#include "ledger/templates/payments/DebtRepayment.hpp"

#include "ledger/core/AsCents.hpp"
#include "ledger/templates/Transfers.hpp"

#include <algorithm>

namespace ledger::templates::payments
{

Cents debtOf(const BalanceView& balances, const Account& debtAccount) noexcept
{
  return std::max(asCents(0), asCents(-balances.balance(debtAccount)));
}

Plan creditRepayingDebt(
  const BalanceView& balances, const Account& fromAccount, const Account& debtAccount, const Account& availableAccount, const PositiveCents& amount) noexcept
{
  const Cents repay = std::min(asCents(amount), debtOf(balances, debtAccount));
  return moves({transferIfAny(fromAccount, debtAccount, repay), transferIfAny(fromAccount, availableAccount, asCents(amount - repay))});
}

} // namespace ledger::templates::payments
