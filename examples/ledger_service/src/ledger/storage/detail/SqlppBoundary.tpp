#pragma once

#include <exception>

#include <sqlpp11/postgresql/exception.h>

namespace ledger::pg
{

template<class T>
StorageResult<T> guarded(const std::function<StorageResult<T>()>& work) noexcept
{
  try // nothrow: sqlpp11
  {
    return work();
  }
  catch (const sqlpp::postgresql::unique_violation& error)
  {
    return StorageResult<T>::fail(StorageFault::Duplicate, error.what());
  }
  catch (const sqlpp::postgresql::broken_connection& error)
  {
    return StorageResult<T>::fail(StorageFault::Failed, std::string("postgres connection: ") + error.what());
  }
  catch (const sqlpp::postgresql::sql_error& error)
  {
    return StorageResult<T>::fail(retryable(error.what()) ? StorageFault::Retryable : StorageFault::Failed, error.what());
  }
  catch (const std::exception& error)
  {
    return StorageResult<T>::fail(StorageFault::Failed, error.what());
  }
}

} // namespace ledger::pg
