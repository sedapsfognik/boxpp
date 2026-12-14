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
  catch (const sqlpp::postgresql::unique_violation& e)
  {
    return StorageResult<T>::fail(StorageFault::Duplicate, e.what());
  }
  catch (const sqlpp::postgresql::broken_connection& e)
  {
    return StorageResult<T>::fail(StorageFault::Failed, std::string("postgres connection: ") + e.what());
  }
  catch (const sqlpp::postgresql::sql_error& e)
  {
    return StorageResult<T>::fail(retryable(e.what()) ? StorageFault::Retryable : StorageFault::Failed, e.what());
  }
  catch (const std::exception& e)
  {
    return StorageResult<T>::fail(StorageFault::Failed, e.what());
  }
}

} // namespace ledger::pg
