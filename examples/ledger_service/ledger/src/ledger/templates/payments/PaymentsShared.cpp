#include "PaymentsShared.hpp"

#include <algorithm>

namespace ledger::templates::payments
{

std::vector<JournalEntryLink> links(const boxpp::Uuid& transactionId, const std::optional<RefId>& stateRowId, const std::optional<RefId>& providerTxId) noexcept
{
  std::vector<JournalEntryLink> out{paymentTransactionLink(transactionId)};
  if (stateRowId)
  {
    out.push_back(paymentTransactionStateLink(*stateRowId));
  }
  if (providerTxId)
  {
    out.push_back(providerTxLink(*providerTxId));
  }
  return out;
}

bool isIn(const std::optional<Funds>& funds, const MoneyConfig& moneyConfig) noexcept
{
  return !funds || moneyConfigOf(*funds) == moneyConfig;
}

Amount debtOf(const BalanceView& v, const Account& debtAccount) noexcept
{
  return std::max<Amount>(0, -v.balance(debtAccount));
}

Plan creditRepayingDebt(
  const BalanceView& v, const Account& fromAccount, const Account& debtAccount, const Account& availableAccount, const PositiveCents& amount) noexcept
{
  const Amount repay = std::min<Amount>(amount.value(), debtOf(v, debtAccount));
  return moves({transferIfAny(fromAccount, debtAccount, repay), transferIfAny(fromAccount, availableAccount, amount - repay)});
}

std::string plannerInput(std::initializer_list<std::string> parts) noexcept
{
  std::string input;
  for (const auto& part : parts)
  {
    input += part + ";";
  }
  return input;
}

} // namespace ledger::templates::payments
