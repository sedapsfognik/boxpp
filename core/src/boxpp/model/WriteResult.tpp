#pragma once

namespace boxpp
{

template<typename DataT>
bool WriteResult<DataT>::ok() const noexcept
{
  return !error.has_value();
}

} // namespace boxpp
