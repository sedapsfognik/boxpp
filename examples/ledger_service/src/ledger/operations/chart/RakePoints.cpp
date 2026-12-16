#include "ledger/operations/chart/RakePoints.hpp"

#include "MoneyConfigValidator.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/ProtocolTypes.hpp"

namespace ledger::chart
{

namespace
{

// The rake points money type of a raked money type; nullopt for one that is never raked.
std::optional<MoneyType> rakePointsMoneyType(const MoneyType raked) noexcept
{
  switch (raked)
  {
    case MoneyType::RealMoney:
      return MoneyType::RakePointsRealMoney;
    case MoneyType::PlayMoney:
      return MoneyType::RakePointsPlayMoney;
    case MoneyType::TournamentMoney:
      return MoneyType::RakePointsTournamentMoney;
    case MoneyType::TournamentChips:
      return MoneyType::RakePointsTournamentChips;
    case MoneyType::Token:
      return MoneyType::RakePointsToken;
    default:
      return std::nullopt; // the ledger's own money types are never raked
  }
}

} // namespace

std::optional<MoneyConfig> rakePointsMoneyConfig(const MoneyConfig& rakedMoneyConfig) noexcept
{
  const std::optional<MoneyType> points = rakePointsMoneyType(rakedMoneyConfig.money_type_id());
  if (!points)
  {
    return std::nullopt;
  }

  return expectValid(MoneyConfigValidator::create({
                       .money_type_id = *points,
                       .currency_id   = rakedMoneyConfig.currency_id(),
                     }),
                     "a rake points money config");
}

} // namespace ledger::chart
