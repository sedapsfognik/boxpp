#include "billing/storage/BillingTx.hpp"

#include "billing/core/Failures.hpp"

#include <exception>

#include <sqlpp11/postgresql/exception.h>

namespace billing
{

namespace
{

// A dead transaction (deadlock, serialization failure, lock timeout): retry the whole request. sqlpp11
// reports their SQLSTATEs only in PostgreSQL's message text.
bool retryable(const std::string& message) noexcept
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos ||
         message.find("lock timeout") != std::string::npos || message.find("canceling statement due to lock timeout") != std::string::npos;
}

} // namespace

BillingTx::BillingTx(sqlpp::postgresql::connection& connection) noexcept : connection_(connection)
{
}

sqlpp::postgresql::connection& BillingTx::connection() noexcept
{
  return connection_;
}

std::optional<BillingFailure> BillingTx::guarded(const std::function<std::optional<BillingFailure>()>& work) noexcept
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

std::optional<BillingFailure> BillingTx::execute(const std::string& sql) noexcept
{
  return guarded(
    [this, &sql]() -> std::optional<BillingFailure>
    {
      connection_.execute(sql);
      return std::nullopt;
    });
}

} // namespace billing
