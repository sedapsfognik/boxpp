#include "support/PostgresSettings.hpp"

#include <charconv>
#include <cstdlib>

#include <system_error>

namespace ledger::test
{

std::string environmentOr(const char* name, const char* fallback) noexcept
{
  const char* value = std::getenv(name);
  return std::string(value ? value : fallback);
}

std::uint32_t postgresPort() noexcept
{
  const std::string text  = environmentOr("LEDGER_TEST_POSTGRES_PORT", "5432");
  std::uint32_t port      = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), port);
  return error == std::errc() && end == text.data() + text.size() && port > 0 && port <= 65535 ? port : 5432;
}

std::shared_ptr<sqlpp::postgresql::connection_config> postgresConfig(const std::string& database) noexcept
{
  auto config      = std::make_shared<sqlpp::postgresql::connection_config>();
  config->host     = environmentOr("LEDGER_TEST_POSTGRES_HOST", "127.0.0.1");
  config->port     = postgresPort();
  config->user     = environmentOr("LEDGER_TEST_POSTGRES_USER", "postgres");
  config->password = environmentOr("LEDGER_TEST_POSTGRES_PASSWORD", "");
  config->dbname   = database;
  return config;
}

bool postgresEnabled() noexcept
{
  const char* value = std::getenv("LEDGER_TEST_POSTGRES");
  return !value || std::string(value) != "0";
}

bool postgresRequired() noexcept
{
  const char* value = std::getenv("LEDGER_TEST_POSTGRES_REQUIRED");
  return value && std::string(value) == "1";
}

} // namespace ledger::test
