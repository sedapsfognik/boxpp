#pragma once

#include <vector>

#include <boxpp/service/ws/WsRoute.hpp>

namespace boxpp
{

class BaseService;

/// Registers every route with the WebSocket server it names; the generated setupWsRoutes() calls
/// it with the routes of its service. Each message gets a new request UUID and, when the server's
/// `log_request` is set, a log line before its handler runs.
void bindWsRoutes(BaseService& service, const std::vector<WsRoute>& routes) noexcept;

} // namespace boxpp
