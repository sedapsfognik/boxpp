#pragma once

namespace boxpp
{

template<typename ResultSet>
MysqlSqlppResultReader::MysqlSqlppResultReader(ResultSet resultSet) noexcept : SqlppResultReaderBase(resultSet)
{
}

} // namespace boxpp
