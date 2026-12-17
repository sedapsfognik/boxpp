#pragma once

#include "Account.hpp"
#include "storage/engine/Ledger.hpp"

#include <string>

namespace ledger::test
{

// Credits `amount` to `account` from house_opening_balance (balance::opened), keyed `key`: what a
// test funds a player with. A refusal fails the test.
void fund(Ledger& ledger, const Account& account, std::int64_t amount, const std::string& key) noexcept;

} // namespace ledger::test
