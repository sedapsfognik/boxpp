#include <boxpp/adapters/sql/MysqlSqlppRowWriter.hpp>

namespace boxpp
{

MysqlSqlppRowWriter::MysqlSqlppRowWriter() noexcept = default;

MysqlSqlppRowWriter::MysqlSqlppRowWriter(const uint64_t id) noexcept : SqlppRowWriterBase(id)
{
}

std::string_view MysqlSqlppRowWriter::getMimeType() const noexcept
{
  return "application/x-mysql-row";
}

} // namespace boxpp
