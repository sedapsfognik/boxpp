#pragma once

// Accounts the tests name that no account builder makes as such. A test names any other account
// through ledger/operations/Accounts.hpp (operations::playerInPlayAccount(…)).

#include "Account.hpp"
#include "MoneyConfig.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "support/TestMoney.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ledger::test
{

// Player `playerId`'s available money: the account the tests name most.
Account availableAccount(std::uint64_t playerId, const MoneyConfig& moneyConfig = kEur) noexcept;

// Any account, whatever its shape: `type` owned by `ownerId` (0 for the house, a pool or a
// counterparty), with ref `ref`. For what no account builder makes: another catalog's account, or a
// shape the catalog refuses.
Account anyAccount(AccountType type, std::uint64_t ownerId, const MoneyConfig& moneyConfig = kEur, const std::string& ref = {}) noexcept;

// Every clearing account of aggregator `aggregatorId`, one per shard (chart::shardCount): its balance is their sum.
std::vector<Account> aggregatorClearingAccounts(const std::string& aggregatorId, const MoneyConfig& moneyConfig = kEur) noexcept;

// Every clearing account of payment provider `provider`, one per shard (chart::shardCount): its balance is their sum.
std::vector<Account> pspClearingAccounts(PaymentProvider provider, const MoneyConfig& moneyConfig = kEur) noexcept;

} // namespace ledger::test
