#pragma once

#include <vector>

namespace boxpp
{

/// The routes of one transport (HttpRoute, WsRoute, RmqRoute, TgRoute, ChronRoute) that the handler
/// files of `Service` register. Each handler macro adds its route when the program starts (the
/// initialiser of a namespace-scope constant); the generated setup*Routes() of `Service` binds
/// them all. One list per service class and route type.
template<typename Service, typename Route>
std::vector<Route>& registeredRoutes() noexcept;

/// Adds `route` to registeredRoutes<Service, Route>(). Returns true, so a handler macro can call it
/// in the initialiser of a namespace-scope constant.
template<typename Service, typename Route>
bool registerRoute(Route route) noexcept;

} // namespace boxpp

#include <boxpp/service/RouteRegistry.tpp>
