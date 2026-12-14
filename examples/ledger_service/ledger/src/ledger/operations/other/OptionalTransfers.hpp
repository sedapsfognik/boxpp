#pragma once

#include "Account.hpp"
#include "TransferLine.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <optional>
#include <vector>

#include <initializer_list>

namespace ledger::operations::other
{

// A request's amount that may be 0 (a freeroll's buy-in, a fee waived, chips issued later) from →
// to: none for 0. Never refused: the amount is never negative.
std::optional<TransferLine> transferIfAny(const Account& fromAccount, const Account& toAccount, const CentsOrZero& amount) noexcept;

// The transfers that move something, in their order.
std::vector<TransferLine> transfersThatMove(std::initializer_list<std::optional<TransferLine>> transfers) noexcept;

} // namespace ledger::operations::other
