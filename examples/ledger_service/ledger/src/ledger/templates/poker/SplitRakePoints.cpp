#include "ledger/templates/poker/SplitRakePoints.hpp"

#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/templates/chart/RakePoints.hpp"

#include <algorithm>
#include <limits>
#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::templates::poker
{

std::vector<Amount> splitRakePoints(Amount rake, const std::vector<HandPlayer>& players) noexcept
{
  std::vector<Amount> points;
  points.reserve(players.size());
  __int128 weights = 0;
  for (const auto& handPlayer : players)
  {
    weights += handPlayer.participation().value();
  }
  // Points that fit an Amount: rake x 10^6 does, and so does every share of it.
  if (rake <= 0 || weights <= 0 || rake > std::numeric_limits<Amount>::max() / chart::kRakePointsPerMinor)
  {
    return std::vector<Amount>(players.size(), 0);
  }
  const __int128 total = static_cast<__int128>(rake) * chart::kRakePointsPerMinor;
  __int128 given       = 0;
  std::vector<std::pair<__int128, std::uint64_t>> remainders; // (remainder, index)
  for (const auto& handPlayer : players)
  {
    const __int128 share = total * handPlayer.participation().value(); // < 2^63 x 2^63: fits
    const Amount mine    = static_cast<Amount>(share / weights);       // at most total
    remainders.emplace_back(share % weights, points.size());
    points.push_back(mine);
    given += mine;
  }
  std::stable_sort(remainders.begin(),
                   remainders.end(),
                   [](const auto& one, const auto& other) noexcept
                   {
                     return one.first > other.first;
                   });
  for (const auto& [remainder, index] : remainders)
  {
    if (given >= total)
    {
      break;
    }
    if (auto* const mine = boxpp::elementAt(points, index))
    {
      ++*mine;
      ++given;
    }
  }
  return points;
}

} // namespace ledger::templates::poker
