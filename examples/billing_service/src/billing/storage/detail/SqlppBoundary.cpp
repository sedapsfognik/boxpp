#include "billing/storage/detail/SqlppBoundary.hpp"

#include "billing/core/Failures.hpp"

#include <exception>

#include <sqlpp11/postgresql/exception.h>

namespace billing::storage
{

bool retryable(const std::string& message) noexcept
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos ||
         message.find("lock timeout") != std::string::npos || message.find("canceling statement due to lock timeout") != std::string::npos;
}

std::optional<BillingFailure> guarded(const std::function<std::optional<BillingFailure>()>& work) noexcept
{
  try // nothrow: sqlpp11
  {
    return work();
  }
  catch (const sqlpp::postgresql::broken_connection& error)
  {
    return unavailable(std::string("postgres 'billing' connection: ") + error.what());
  }
  catch (const sqlpp::postgresql::sql_error& error)
  {
    return retryable(error.what()) ? unavailable(std::string("postgres 'billing' busy: ") + error.what())
                                   : internal(std::string("postgres 'billing': ") + error.what());
  }
  catch (const std::exception& error)
  {
    return internal(std::string("postgres 'billing': ") + error.what());
  }
}

} // namespace billing::storage
