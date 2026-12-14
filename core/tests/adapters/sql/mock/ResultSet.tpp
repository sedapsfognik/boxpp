#pragma once

namespace mock_sqlpp
{

template<typename Row>
typename std::vector<Row>::iterator ResultSet<Row>::begin()
{
  return rows.begin();
}

template<typename Row>
typename std::vector<Row>::iterator ResultSet<Row>::end()
{
  return rows.end();
}

template<typename Row>
typename std::vector<Row>::const_iterator ResultSet<Row>::begin() const
{
  return rows.begin();
}

template<typename Row>
typename std::vector<Row>::const_iterator ResultSet<Row>::end() const
{
  return rows.end();
}

} // namespace mock_sqlpp
