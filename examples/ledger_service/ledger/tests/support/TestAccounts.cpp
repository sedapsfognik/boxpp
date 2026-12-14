#include "support/TestAccounts.hpp"

#include "ledger/operations/Accounts.hpp"
#include "support/TestValues.hpp"

namespace ledger::test
{

Account availableAccount(const std::uint64_t playerId, const MoneyConfig& moneyConfig) noexcept
{
  return operations::playerAvailableAccount(strong<PlayerId>(playerId), moneyConfig);
}

Account anyAccount(const AccountType type, const std::uint64_t ownerId, const MoneyConfig& moneyConfig, const std::string& ref) noexcept
{
  return operations::account(type, strong<OwnerId>(ownerId), moneyConfig, strong<AccountRef>(ref));
}

} // namespace ledger::test
