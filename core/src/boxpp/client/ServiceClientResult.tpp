#pragma once

namespace boxpp
{

template<typename T>
bool ServiceClientResult<T>::ok() const noexcept
{
  return !error.has_value() && data != nullptr;
}

} // namespace boxpp
