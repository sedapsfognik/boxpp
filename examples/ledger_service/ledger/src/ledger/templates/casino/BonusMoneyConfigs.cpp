#include "ledger/templates/casino/BonusMoneyConfigs.hpp"

#include "ledger/templates/MoneyConfigs.hpp"

namespace ledger::templates::casino
{

MoneyConfig allowanceMoneyConfig(const MoneyConfig& moneyConfig) noexcept
{
  return moneyConfigOf(MoneyType::Allowance, moneyConfig.currency_id());
}

MoneyConfig slotMoneyConfig(const Currency currency) noexcept
{
  return moneyConfigOf(MoneyType::BonusSlot, currency);
}

} // namespace ledger::templates::casino
