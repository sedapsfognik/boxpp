#pragma once

namespace boxpp
{

template<typename ModelT>
bool CreateResult<ModelT>::ok() const noexcept
{
  return !error.has_value();
}

} // namespace boxpp
