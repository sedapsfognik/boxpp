#pragma once

namespace boxpp
{

template<typename T>
bool ClientResult<T>::ok() const noexcept
{
  return !error.has_value() && data != nullptr;
}

} // namespace boxpp
