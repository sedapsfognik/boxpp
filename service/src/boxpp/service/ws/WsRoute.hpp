#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <boxpp/service/ws/WsMessage.hpp>
#include <boxpp/service/ws/WsServer.hpp>

namespace boxpp
{

class BaseService;

/// One WebSocket message type a service handles (`ws/<server>/<Model>` in its spec), as BOXPP_WS
/// registers it (WsRouteMacros.hpp) and bindWsRoutes (WsRouteBinding.hpp) serves it.
struct WsRoute
{
  std::string server;   ///< the resources.websocket name
  std::string path;     ///< the server's path, "/public"
  std::uint32_t typeId; ///< the envelope's type_id
  std::string label;    ///< "public/JoinTable", for the logs
  /// Runs the handler on a message of this type (boxpp::callWsHandler); gets its own route.
  std::function<void(BaseService& service, const WsRoute& route, WsServer::WsConnectionHdl connection, const WsMessage& message)> handler;
};

} // namespace boxpp
