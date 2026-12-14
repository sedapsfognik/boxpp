#pragma once

#include "HandPlayer.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <vector>

namespace ledger::operations::poker
{

// The points each player gets for a hand: rake x kRakePointsPerMinor split by `participation`,
// largest remainder, ties to the earlier player. All 0 if rake is 0.
std::vector<Cents> splitRakePoints(const Cents& rake, const std::vector<HandPlayer>& players) noexcept;

} // namespace ledger::operations::poker
