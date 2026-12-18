#include "logic/operations/casino/BonusMoneyConfigs.hpp"

#include "logic/operations/MoneyConfigs.hpp"

namespace ledger::operations::casino
{

MoneyConfig getAllowanceMoneyConfig(const Currency currency) noexcept
{
  return getMoneyConfig(MoneyType::Allowance, currency);
}

MoneyConfig getSlotMoneyConfig(const Currency currency) noexcept
{
  return getMoneyConfig(MoneyType::BonusSlot, currency);
}

} // namespace ledger::operations::casino
