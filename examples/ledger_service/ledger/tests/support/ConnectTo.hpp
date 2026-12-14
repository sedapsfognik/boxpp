#pragma once

#include "support/Connected.hpp"

#include <string>

namespace ledger::test
{

// A connection to `database` on the test server. Connecting is sqlpp11's, which throws: the one
// place the tests catch it.
Connected connectTo(const std::string& database) noexcept;

} // namespace ledger::test
