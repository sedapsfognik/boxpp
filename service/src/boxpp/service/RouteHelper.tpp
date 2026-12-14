#pragma once

#include <boxpp/service/RouteHelper.hpp>

namespace boxpp
{

template<typename RouteHelper, typename Service>
RouteHelper& asRouteHelper(Service& service) noexcept
{
  return *reinterpret_cast<RouteHelper*>(&service); // safe: RouteHelper derives from Service and adds no data member
}

} // namespace boxpp
