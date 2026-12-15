#pragma once

#include "LedgerOptions.hpp"

#include <cstdint>

namespace ledger::test
{

// How the tests' engines run: posting as "test", `maxRetries` retries of a busy database.
LedgerOptions testOptions(std::uint32_t maxRetries = 5) noexcept;

} // namespace ledger::test
