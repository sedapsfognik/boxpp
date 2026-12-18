#include <vector>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/LogPreview.hpp>
#include <boxpp/service/RequestUuid.hpp>
#include <boxpp/service/ws/WsRouteBinding.hpp>
#include <boxpp/service/ws/WsServer.hpp>
#include <settings/WsSettings.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

void bindWsRoutes(BaseService& service, const std::vector<WsRoute>& routes) noexcept
{
  for (const WsRoute& route : routes)
  {
    const WsSettings::CPtr wsSettings = service.getWsSettings(route.server);
    const bool logRequests            = wsSettings && wsSettings->logRequest().value_or(false);
    service.getWsServer(route.server)
      .registerHandler(route.path,
                       route.typeId,
                       [&service, route, logRequests](const WsServer::Connection connection, const WsMessage& message)
                       {
                         threadRequestUuid() = generateRequestUuid();
                         if (logRequests)
                         {
                           spdlog::info("[ws] request  ip={} {} type_id={} request_uuid={} data={}",
                                        WsServer::getRemoteIp(connection),
                                        route.label,
                                        message.typeId,
                                        threadRequestUuid(),
                                        bodyPreview(message.data));
                         }

                         route.handler(service, route, connection, message);
                       });
  }
}

} // namespace boxpp
