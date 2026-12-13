#include "OtherShared.hpp"

#include "ledger/core/CheckedArithmetic.hpp"

namespace ledger::templates::other
{

std::optional<TransferLine> transferIfAny(const Account& fromAccount, const Account& toAccount, const CentsOrZero& amount) noexcept
{
  if (amount == 0)
  {
    return std::nullopt;
  }
  return transfer(fromAccount, toAccount, certain(PositiveCents::create(amount.value()), "a CentsOrZero above 0"));
}

std::vector<TransferLine> moving(std::initializer_list<std::optional<TransferLine>> transfers) noexcept
{
  std::vector<TransferLine> moved;
  moved.reserve(transfers.size());
  for (const auto& line : transfers)
  {
    if (line)
    {
      moved.push_back(*line);
    }
  }
  return moved;
}

Planner burnAll(const Account& heldAccount, const Account& chipIssuerAccount) noexcept
{
  return [heldAccount, chipIssuerAccount](const BalanceView& view) noexcept
  {
    const Amount chips = view.balance(heldAccount);
    return chips > 0 ? moves({templates::transferIfAny(heldAccount, chipIssuerAccount, chips)}, {heldAccount}) : planned({});
  };
}

Result<TransferLine> signedTransfer(const Account& houseAccount, const Account& availableAccount, const FundsChange& funds) noexcept
{
  const Amount amount = funds.amount().value();
  const auto taken    = checked::neg(amount);
  if (amount == 0 || !taken)
  {
    return Result<TransferLine>::fail("amount must not be 0 (nor the lowest int64, which has no positive counterpart)");
  }
  return amount > 0 ? transfer(houseAccount, availableAccount, amount) : transfer(availableAccount, houseAccount, *taken);
}

std::string notOneMoneyConfig() noexcept
{
  return "the amounts must be in one money type and currency";
}

} // namespace ledger::templates::other
