#pragma once

namespace boxpp
{

template<typename T>
Failure::operator ServiceResult<T>() const noexcept
{
  return ServiceResult<T>::ofError(error);
}

} // namespace boxpp
