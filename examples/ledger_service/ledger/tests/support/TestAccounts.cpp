#include "support/TestAccounts.hpp"

#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/chart/ShardCount.hpp"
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

std::vector<Account> aggregatorClearingAccounts(const std::string& aggregatorId, const MoneyConfig& moneyConfig) noexcept
{
  std::vector<Account> shards;
  for (std::uint32_t shard = 0; shard < chart::shardCount(AccountType::CasinoAggregatorClearing); ++shard)
  {
    shards.push_back(operations::casinoAggregatorClearingAccount(strong<AggregatorId>(aggregatorId), moneyConfig, shard));
  }
  return shards;
}

std::vector<Account> pspClearingAccounts(const PaymentProvider provider, const MoneyConfig& moneyConfig) noexcept
{
  std::vector<Account> shards;
  for (std::uint32_t shard = 0; shard < chart::shardCount(AccountType::PspClearing); ++shard)
  {
    shards.push_back(operations::pspClearingAccount(provider, moneyConfig, shard));
  }
  return shards;
}

} // namespace ledger::test
