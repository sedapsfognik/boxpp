#pragma once

namespace boxpp
{

template<typename Row>
PostgresSqlppRowReader::PostgresSqlppRowReader(const Row& row) noexcept : SqlppRowReaderBase(row)
{
}

} // namespace boxpp
