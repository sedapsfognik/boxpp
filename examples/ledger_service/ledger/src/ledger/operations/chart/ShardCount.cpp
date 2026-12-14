#include "ledger/operations/chart/ShardCount.hpp"

namespace ledger::chart
{

std::uint32_t shardCount(const AccountType type) noexcept
{
  switch (type)
  {
    case AccountType::HouseRake:
    case AccountType::HouseRakePointsIssuer:
      return 16;
    case AccountType::CasinoAggregatorClearing:
      return 64;
    default:
      return 1;
  }
}

} // namespace ledger::chart
