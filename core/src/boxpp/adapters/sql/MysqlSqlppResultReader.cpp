#include <boxpp/adapters/sql/MysqlSqlppResultReader.hpp>

namespace boxpp
{

std::string_view MysqlSqlppResultReader::getMimeType() const noexcept
{
  return "application/x-mysql-result";
}

} // namespace boxpp
