#pragma once

#include <utility>
#include <vector>

#include <boxpp/service/RouteRegistry.hpp>

namespace boxpp
{

template<typename Service, typename Route>
std::vector<Route>& registeredRoutes() noexcept
{
  static std::vector<Route> routes;
  return routes;
}

template<typename Service, typename Route>
bool registerRoute(Route route) noexcept
{
  registeredRoutes<Service, Route>().push_back(std::move(route));
  return true;
}

} // namespace boxpp
