#include "ledger/operations/MoneyConfigs.hpp"

#include "MoneyConfigValidator.hpp"
#include "ledger/core/ExpectValid.hpp"

namespace ledger::operations
{

MoneyConfig moneyConfigOf(const MoneyType moneyType, const Currency currency) noexcept
{
  return expectValid(MoneyConfigValidator::create({
                       .money_type_id = moneyType,
                       .currency_id   = currency,
                     }),
                     "a money config");
}

MoneyConfig moneyConfigOf(const Funds& funds) noexcept
{
  return moneyConfigOf(funds.money_type_id(), funds.currency_id());
}

MoneyConfig moneyConfigOf(const FundsOrZero& funds) noexcept
{
  return moneyConfigOf(funds.money_type_id(), funds.currency_id());
}

MoneyConfig moneyConfigOf(const FundsChange& funds) noexcept
{
  return moneyConfigOf(funds.money_type_id(), funds.currency_id());
}

MoneyConfig moneyConfigOf(const SignedFunds& funds) noexcept
{
  return moneyConfigOf(funds.money_type_id(), funds.currency_id());
}

MoneyConfig moneyConfigOf(const Account& account) noexcept
{
  return moneyConfigOf(account.money_type_id(), account.currency_id());
}

bool inMoneyConfig(const std::optional<Funds>& funds, const MoneyConfig& moneyConfig) noexcept
{
  return !funds || moneyConfigOf(*funds) == moneyConfig;
}

} // namespace ledger::operations
