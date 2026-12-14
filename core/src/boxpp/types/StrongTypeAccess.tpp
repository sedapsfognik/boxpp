#pragma once

#include <utility>

namespace boxpp::detail
{

template<typename T, typename V>
T StrongTypeAccess::make(V&& value) noexcept
{
  return T(typename T::value_type(std::forward<V>(value)));
}

template<typename T>
T StrongTypeAccess::placeholder() noexcept
{
  return T(typename T::value_type{});
}

} // namespace boxpp::detail
