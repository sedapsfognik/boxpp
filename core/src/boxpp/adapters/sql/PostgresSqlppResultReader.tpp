#pragma once

namespace boxpp
{

template<typename ResultSet>
PostgresSqlppResultReader::PostgresSqlppResultReader(ResultSet resultSet) noexcept : SqlppResultReaderBase(resultSet)
{
}

} // namespace boxpp
