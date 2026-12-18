#include "logic/operations/other/SignedTransfer.hpp"

#include "logic/core/AsCents.hpp"
#include "logic/core/CheckedArithmetic.hpp"
#include "logic/operations/Transfers.hpp"

#include <optional>

namespace ledger::operations::other
{

Result<TransferLine> getSignedTransfer(const Account& houseAccount, const Account& availableAccount, const FundsChange& funds) noexcept
{
  const Cents amount               = asCents(funds.amount());
  const std::optional<Cents> taken = checked::neg(amount);
  if (amount == 0 || !taken)
  {
    return Result<TransferLine>::fail("amount must not be 0 (nor the lowest int64, which has no positive counterpart)");
  }

  return amount > 0 ? transfer(houseAccount, availableAccount, amount) : transfer(availableAccount, houseAccount, *taken);
}

} // namespace ledger::operations::other
