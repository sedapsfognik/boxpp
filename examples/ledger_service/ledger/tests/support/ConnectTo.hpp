#pragma once

#include "support/TestConnection.hpp"

#include <string>

namespace ledger::test
{

// A connection to `database` on the test server. Connecting is sqlpp11's, which throws: the one
// place the tests catch it.
TestConnection connectTo(const std::string& database) noexcept;

} // namespace ledger::test
