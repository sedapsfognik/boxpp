#pragma once

#include "HandAllocation.hpp"
#include "HandSettlement.hpp"
#include "ledger/core/Result.hpp"

namespace ledger::operations::poker
{

// Allocation rule v1 (Appendix F §F.2), pot by pot:
//  1. rake from contributors pro rata to their contribution;
//  2. each contributor's remaining chips to the winners pro rata to their share; a winner's
//     transfer to themself is dropped;
//  3. rounding: largest remainder; ties go to the earlier entry in the clockwise order.
// The allocation's nets are every player an edge moves, by player id. Returns an error for
// inconsistent input.
Result<HandAllocation> allocateHand(const HandSettlement& hand) noexcept;

} // namespace ledger::operations::poker
