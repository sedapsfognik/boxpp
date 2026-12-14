#pragma once

namespace boxpp
{

template<typename Row>
MysqlSqlppRowReader::MysqlSqlppRowReader(const Row& row) noexcept : SqlppRowReaderBase(row)
{
}

} // namespace boxpp
