#pragma once

namespace boxpp::detail
{

template<typename RowReader>
template<typename ResultSet>
SqlppResultReaderBase<RowReader>::SqlppResultReaderBase(ResultSet& resultSet) noexcept
{
  for (const auto& row : resultSet)
  {
    rows_.emplace_back(row);
  }
}

} // namespace boxpp::detail
