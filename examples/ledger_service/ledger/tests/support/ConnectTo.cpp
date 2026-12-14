#include "support/ConnectTo.hpp"

#include "support/PostgresSettings.hpp"

#include <exception>

namespace ledger::test
{

TestConnection connectTo(const std::string& database) noexcept
{
  try // nothrow: sqlpp11
  {
    return TestConnection{
      .connection = std::make_unique<sqlpp::postgresql::connection>(postgresConfig(database)),
      .error      = {},
    };
  }
  catch (const std::exception& error)
  {
    return TestConnection{
      .connection = nullptr,
      .error      = error.what(),
    };
  }
}

} // namespace ledger::test
