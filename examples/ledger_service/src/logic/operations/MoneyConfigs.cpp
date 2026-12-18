#include "logic/operations/MoneyConfigs.hpp"

#include "MoneyConfigValidator.hpp"
#include "logic/core/ExpectValid.hpp"

namespace ledger::operations
{

MoneyConfig getMoneyConfig(const MoneyType moneyType, const Currency currency) noexcept
{
  return expectValid(MoneyConfigValidator::create({
                       .moneyTypeId = moneyType,
                       .currencyId  = currency,
                     }),
                     "a money config");
}

MoneyConfig getMoneyConfig(const Funds& funds) noexcept
{
  return getMoneyConfig(funds.moneyTypeId(), funds.currencyId());
}

MoneyConfig getMoneyConfig(const FundsOrZero& funds) noexcept
{
  return getMoneyConfig(funds.moneyTypeId(), funds.currencyId());
}

MoneyConfig getMoneyConfig(const FundsChange& funds) noexcept
{
  return getMoneyConfig(funds.moneyTypeId(), funds.currencyId());
}

MoneyConfig getMoneyConfig(const SignedFunds& funds) noexcept
{
  return getMoneyConfig(funds.moneyTypeId(), funds.currencyId());
}

MoneyConfig getMoneyConfig(const Account& account) noexcept
{
  return getMoneyConfig(account.moneyTypeId(), account.currencyId());
}

bool inMoneyConfig(const std::optional<Funds>& funds, const MoneyConfig& moneyConfig) noexcept
{
  return !funds || getMoneyConfig(*funds) == moneyConfig;
}

} // namespace ledger::operations
