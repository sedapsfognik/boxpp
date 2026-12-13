#include "support/TestAccounts.hpp"

#include "ledger/templates/Accounts.hpp"
#include "support/TestValues.hpp"

namespace ledger::test
{

Account availableAccount(const std::uint64_t playerId, const MoneyConfig& moneyConfig) noexcept
{
  return templates::playerAvailableAccount(strong<PlayerId>(playerId), moneyConfig);
}

Account anyAccount(const AccountType type, const std::uint64_t ownerId, const MoneyConfig& moneyConfig, const std::string& ref) noexcept
{
  return templates::account(type, strong<OwnerId>(ownerId), moneyConfig, strong<AccountRef>(ref));
}

} // namespace ledger::test
