#pragma once

#include <exception>

#include <boxpp/service/storage/postgres/PostgresFailures.hpp>

namespace boxpp
{

template<typename T>
StorageResult<T> guardedPostgres(const std::string_view database, const std::function<StorageResult<T>()>& work) noexcept
{
  try // nothrow: sqlpp11
  {
    return work();
  }
  catch (const std::exception& error)
  {
    return StorageResult<T>::fail(postgresFailure(database, error));
  }
}

} // namespace boxpp
