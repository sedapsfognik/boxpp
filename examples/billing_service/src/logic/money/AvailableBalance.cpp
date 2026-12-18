#include "logic/money/AvailableBalance.hpp"

#include "generated/cpp/enums/AccountType.hpp"
#include "generated/cpp/models/AccountBalance.hpp"

#include <optional>

#include <boxpp/Fatal.hpp>

namespace billing::money
{

billing_api::Cents getAvailableBalance(const PlayerBalances& playerBalances, const MoneyConfig& moneyConfig) noexcept
{
  for (const AccountBalance& account : playerBalances.accounts())
  {
    if (account.typeId() == billing_api::AccountType::PlayerAvailable && account.moneyTypeId() == moneyConfig.moneyTypeId() &&
        account.currencyId() == moneyConfig.currencyId())
    {
      return account.balance();
    }
  }

  // No such account yet: nothing available.
  const std::optional<billing_api::Cents> zero = billing_api::Cents::create(0).value;
  if (!zero)
  {
    boxpp::fatal("0 is not Cents");
  }

  return *zero;
}

} // namespace billing::money
