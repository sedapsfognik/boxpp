#pragma once

#include "Account.hpp"
#include "Plan.hpp"
#include "TransferLine.hpp"

#include <string>
#include <vector>

namespace ledger
{

// A Plan that refuses the journal entry (PreconditionFailed) with these words.
Plan rejected(const std::string& why) noexcept;

// A Plan that adds these transfers (zero amounts aren't transfers: a planner leaves them out) and
// closes these accounts.
Plan planned(std::vector<TransferLine> transfers, std::vector<Account> closeAfter = {}) noexcept;

} // namespace ledger
