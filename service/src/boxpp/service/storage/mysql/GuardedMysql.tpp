#pragma once

#include <exception>

#include <boxpp/service/storage/mysql/MysqlErrors.hpp>

namespace boxpp
{

template<typename T>
StorageResult<T> guardedMysql(const std::string_view database, sqlpp::mysql::connection& connection, const std::function<StorageResult<T>()>& work) noexcept
{
  try // nothrow: sqlpp11
  {
    return work();
  }
  catch (const std::exception& error)
  {
    return StorageResult<T>::ofError(mysqlError(database, connection, error));
  }
}

} // namespace boxpp
