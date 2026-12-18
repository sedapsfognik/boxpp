#include "support/TestAccounts.hpp"

#include "generated/cpp/enums/PspIdConversions.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/chart/ShardCount.hpp"
#include "support/TestValues.hpp"

#include <string>

namespace ledger::test
{

Account availableAccount(const std::uint64_t playerId, const MoneyConfig& moneyConfig) noexcept
{
  return operations::getPlayerAvailableAccount(strong<PlayerId>(playerId), moneyConfig);
}

Account anyAccount(const AccountType type, const std::uint64_t ownerId, const MoneyConfig& moneyConfig, const std::string& ref) noexcept
{
  return operations::getAccount(type, strong<OwnerId>(ownerId), moneyConfig, strong<AccountRef>(ref));
}

std::vector<Account> aggregatorClearingAccounts(const std::string& aggregatorId, const MoneyConfig& moneyConfig) noexcept
{
  std::vector<Account> shards;
  for (std::uint32_t shard = 0; shard < chart::getShardCount(AccountType::CasinoAggregatorClearing); ++shard)
  {
    shards.push_back(anyAccount(AccountType::CasinoAggregatorClearing, 0, moneyConfig, aggregatorId + ":" + std::to_string(shard)));
  }

  return shards;
}

std::vector<Account> pspClearingAccounts(const PspId provider, const MoneyConfig& moneyConfig) noexcept
{
  std::vector<Account> shards;
  for (std::uint32_t shard = 0; shard < chart::getShardCount(AccountType::PspClearing); ++shard)
  {
    shards.push_back(anyAccount(AccountType::PspClearing, 0, moneyConfig, ledger_api::toStringStd(provider) + ":" + std::to_string(shard)));
  }

  return shards;
}

} // namespace ledger::test
