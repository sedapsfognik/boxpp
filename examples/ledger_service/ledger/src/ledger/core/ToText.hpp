#pragma once

#include "Account.hpp"
#include "MoneyConfig.hpp"

#include <string>

namespace ledger
{

// Stable text forms, part of some idempotency keys (opening balance, restore): keep them once used
// in production. "1/978"; "type=1 owner=5 unit=1/978 ref=t1" ("unit=" is the money config: the
// word stays, it is in stored keys).
std::string toText(const MoneyConfig& moneyConfig) noexcept;
std::string toText(const Account& account) noexcept;

} // namespace ledger
