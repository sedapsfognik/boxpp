#pragma once

#include "Plan.hpp"
#include "ledger/core/BalanceView.hpp"

#include <functional>

namespace ledger
{

// More transfers decided under the locks, on the balances there.
using Planner = std::function<Plan(const BalanceView&)>;

} // namespace ledger
