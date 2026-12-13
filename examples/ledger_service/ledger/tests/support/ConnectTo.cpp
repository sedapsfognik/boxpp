#include "support/ConnectTo.hpp"

#include "support/PostgresSettings.hpp"

#include <exception>

namespace ledger::test
{

Connected connectTo(const std::string& database) noexcept
{
  try // nothrow: sqlpp11
  {
    return Connected{
      .conn  = std::make_unique<sqlpp::postgresql::connection>(postgresConfig(database)),
      .error = {},
    };
  }
  catch (const std::exception& e)
  {
    return Connected{
      .conn  = nullptr,
      .error = e.what(),
    };
  }
}

} // namespace ledger::test
