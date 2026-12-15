#pragma once

// The test database's settings, from the environment (README, "Build and test").

#include <cstdint>
#include <memory>
#include <string>

#include <sqlpp11/postgresql/connection_config.h>

namespace ledger::test
{

// The variable `name`, or `fallback` when it is unset.
std::string environmentOr(const char* name, const char* fallback) noexcept;

// LEDGER_TEST_POSTGRES_PORT, 5432 when it is unset or not a port.
std::uint32_t postgresPort() noexcept;

// A connection to `database` on the test server (LEDGER_TEST_POSTGRES_HOST/PORT/USER/PASSWORD).
std::shared_ptr<sqlpp::postgresql::connection_config> postgresConfig(const std::string& database) noexcept;

// Whether the PostgreSQL tests run (LEDGER_TEST_POSTGRES isn't "0"), and whether a server that
// isn't there fails them rather than skips them (LEDGER_TEST_POSTGRES_REQUIRED is "1").
bool postgresEnabled() noexcept;
bool postgresRequired() noexcept;

} // namespace ledger::test
