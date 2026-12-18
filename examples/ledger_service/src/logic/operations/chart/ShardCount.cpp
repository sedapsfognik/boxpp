#include "logic/operations/chart/ShardCount.hpp"

namespace ledger::chart
{

std::uint32_t getShardCount(const AccountType type) noexcept
{
  switch (type)
  {
    case AccountType::HouseRake:
    case AccountType::HouseRakePointsIssuer:
      return 16;
    case AccountType::CasinoAggregatorClearing:
    case AccountType::PspClearing:
    case AccountType::HousePspFeeExpense:
    case AccountType::TaxPayable:
    case AccountType::HouseFeeIncome:
    case AccountType::BonusControlSource:
    case AccountType::HouseConfiscation:
    case AccountType::HouseBonusForfeit:
    case AccountType::HouseRakebackExpense:
    case AccountType::HousePayrollExpense:
    case AccountType::HouseCompensationExpense:
    case AccountType::HouseOverlayExpense:
    case AccountType::HouseBadDebtExpense:
    case AccountType::HouseManagedFloat:
    case AccountType::HouseFxPosition:
    case AccountType::HouseManualAdjustment:
    case AccountType::HouseOpeningBalance:
      return 64;
    default:
      return 1;
  }
}

} // namespace ledger::chart
