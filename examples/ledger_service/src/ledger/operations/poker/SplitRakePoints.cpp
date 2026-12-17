#include "ledger/operations/poker/SplitRakePoints.hpp"

#include "ledger/core/AsCents.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/operations/chart/RakePoints.hpp"

#include <algorithm>
#include <limits>
#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::operations::poker
{

std::vector<Cents> splitRakePoints(const Cents& rake, const std::vector<HandPlayer>& players) noexcept
{
  std::vector<std::int64_t> points;
  points.reserve(players.size());
  __int128 weightSum = 0;
  for (const HandPlayer& handPlayer : players)
  {
    weightSum += handPlayer.participation().value();
  }

  // Points that fit a Cents: rake x 10^6 does, and so does every share of it.
  if (rake <= 0 || weightSum <= 0 || rake > std::numeric_limits<std::int64_t>::max() / chart::kRakePointsPerMinor)
  {
    return std::vector<Cents>(players.size(), asCents(0));
  }

  const __int128 total = static_cast<__int128>(rake.value()) * chart::kRakePointsPerMinor;
  __int128 given       = 0;
  std::vector<std::pair<__int128, std::uint64_t>> remainders; // (remainder, index)
  for (const HandPlayer& handPlayer : players)
  {
    const __int128 share    = total * handPlayer.participation().value();   // < 2^63 x 2^63: fits
    const std::int64_t mine = static_cast<std::int64_t>(share / weightSum); // at most total
    remainders.emplace_back(share % weightSum, points.size());
    points.push_back(mine);
    given += mine;
  }

  std::stable_sort(remainders.begin(),
                   remainders.end(),
                   [](const std::pair<__int128, std::uint64_t>& one, const std::pair<__int128, std::uint64_t>& other) noexcept
                   {
                     return one.first > other.first;
                   });

  for (const auto& [remainder, index] : remainders)
  {
    if (given >= total)
    {
      break;
    }

    if (std::int64_t* const mine = boxpp::elementAt(points, index))
    {
      ++*mine;
      ++given;
    }
  }

  std::vector<Cents> pointsAsCents;
  pointsAsCents.reserve(points.size());
  for (const std::int64_t mine : points)
  {
    pointsAsCents.push_back(asCents(mine));
  }

  return pointsAsCents;
}

} // namespace ledger::operations::poker
