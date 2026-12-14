#pragma once

#include <vector>

namespace mock_sqlpp
{

/// A result set shaped like sqlpp11's: a range of rows.
template<typename Row>
struct ResultSet
{
  typename std::vector<Row>::iterator begin();
  typename std::vector<Row>::iterator end();
  typename std::vector<Row>::const_iterator begin() const;
  typename std::vector<Row>::const_iterator end() const;

  std::vector<Row> rows;
};

} // namespace mock_sqlpp

#include "ResultSet.tpp"
