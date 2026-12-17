#include "logic/operations/casino/BonusMoneyConfigs.hpp"

#include "logic/operations/MoneyConfigs.hpp"

namespace ledger::operations::casino
{

MoneyConfig allowanceMoneyConfig(const Currency currency) noexcept
{
  return moneyConfigOf(MoneyType::Allowance, currency);
}

MoneyConfig slotMoneyConfig(const Currency currency) noexcept
{
  return moneyConfigOf(MoneyType::BonusSlot, currency);
}

} // namespace ledger::operations::casino
