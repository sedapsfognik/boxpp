#pragma once

#include "HandPlayer.hpp"
#include "ledger/core/Amount.hpp"

#include <vector>

namespace ledger::templates::poker
{

// The points each player gets for a hand: rake x kRakePointsPerMinor split by `participation`,
// largest remainder, ties to the earlier player. All 0 if rake is 0.
std::vector<Amount> splitRakePoints(Amount rake, const std::vector<HandPlayer>& players) noexcept;

} // namespace ledger::templates::poker
