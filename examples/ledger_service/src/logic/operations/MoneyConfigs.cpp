#include "logic/operations/MoneyConfigs.hpp"

#include "MoneyConfigValidator.hpp"
#include "logic/core/ExpectValid.hpp"

namespace ledger::operations
{

MoneyConfig getMoneyConfig(const MoneyType moneyType, const Currency currency) noexcept
{
  return expectValid(MoneyConfigValidator::create({
                       .money_type_id = moneyType,
                       .currency_id   = currency,
                     }),
                     "a money config");
}

MoneyConfig getMoneyConfig(const Funds& funds) noexcept
{
  return getMoneyConfig(funds.money_type_id(), funds.currency_id());
}

MoneyConfig getMoneyConfig(const FundsOrZero& funds) noexcept
{
  return getMoneyConfig(funds.money_type_id(), funds.currency_id());
}

MoneyConfig getMoneyConfig(const FundsChange& funds) noexcept
{
  return getMoneyConfig(funds.money_type_id(), funds.currency_id());
}

MoneyConfig getMoneyConfig(const SignedFunds& funds) noexcept
{
  return getMoneyConfig(funds.money_type_id(), funds.currency_id());
}

MoneyConfig getMoneyConfig(const Account& account) noexcept
{
  return getMoneyConfig(account.money_type_id(), account.currency_id());
}

bool inMoneyConfig(const std::optional<Funds>& funds, const MoneyConfig& moneyConfig) noexcept
{
  return !funds || getMoneyConfig(*funds) == moneyConfig;
}

} // namespace ledger::operations
