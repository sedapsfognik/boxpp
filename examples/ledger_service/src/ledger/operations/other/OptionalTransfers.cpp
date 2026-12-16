#include "ledger/operations/other/OptionalTransfers.hpp"

#include "ledger/core/ExpectValid.hpp"
#include "ledger/operations/Transfers.hpp"

namespace ledger::operations::other
{

std::optional<TransferLine> transferIfAny(const Account& fromAccount, const Account& toAccount, const CentsOrZero& amount) noexcept
{
  if (amount == 0)
  {
    return std::nullopt;
  }

  return transfer(fromAccount, toAccount, expectValid(PositiveCents::create(amount.value()), "a CentsOrZero above 0"));
}

std::vector<TransferLine> transfersThatMove(std::initializer_list<std::optional<TransferLine>> transfers) noexcept
{
  std::vector<TransferLine> moved;
  moved.reserve(transfers.size());
  for (const std::optional<TransferLine>& line : transfers)
  {
    if (line)
    {
      moved.push_back(*line);
    }
  }

  return moved;
}

} // namespace ledger::operations::other
