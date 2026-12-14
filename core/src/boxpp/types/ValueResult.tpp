#pragma once

namespace boxpp
{

template<typename T>
bool ValueResult<T>::ok() const noexcept
{
  return !error.has_value();
}

} // namespace boxpp
