#pragma once

#include "Account.hpp"
#include "FundsChange.hpp"
#include "TransferLine.hpp"
#include "logic/core/Result.hpp"

namespace ledger::operations::other
{

// A signed change between a house account and the player's available money: a positive amount
// from the house, a negative one back to it. Refused for 0 and for the lowest int64.
Result<TransferLine> getSignedTransfer(const Account& houseAccount, const Account& availableAccount, const FundsChange& funds) noexcept;

} // namespace ledger::operations::other
