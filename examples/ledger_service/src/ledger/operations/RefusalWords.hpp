#pragma once

#include <string>

namespace ledger::operations
{

// The words an operation refuses a request with when its amounts are in different money configs.
std::string notOneMoneyConfig() noexcept;
// The same for a casino bonus's request whose amounts aren't in the bonus's money config.
std::string notInBonusMoneyConfig() noexcept;

} // namespace ledger::operations
