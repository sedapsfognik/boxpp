#pragma once

#include <exception>

#include <sqlpp11/postgresql/exception.h>

namespace ledger::pg
{

template<class T>
boxpp::StorageResult<T> guarded(const std::function<boxpp::StorageResult<T>()>& work) noexcept
{
  try // nothrow: sqlpp11
  {
    return work();
  }
  catch (const sqlpp::postgresql::unique_violation& error)
  {
    return boxpp::StorageResult<T>::fail(boxpp::StorageFault::Duplicate, error.what());
  }
  catch (const sqlpp::postgresql::broken_connection& error)
  {
    return boxpp::StorageResult<T>::fail(boxpp::StorageFault::Failed, std::string("postgres connection: ") + error.what());
  }
  catch (const sqlpp::postgresql::sql_error& error)
  {
    return boxpp::StorageResult<T>::fail(retryable(error.what()) ? boxpp::StorageFault::Retryable : boxpp::StorageFault::Failed, error.what());
  }
  catch (const std::exception& error)
  {
    return boxpp::StorageResult<T>::fail(boxpp::StorageFault::Failed, error.what());
  }
}

} // namespace ledger::pg
