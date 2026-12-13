#include <cstdint>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/DebugData.hpp>
#include <boxpp/service/LogPreview.hpp>
#include <boxpp/service/ws/WsHandlerCall.hpp>
#include <boxpp/service/ws/WsServer.hpp>
#include <settings/WsSettings.hpp>
#include <spdlog/spdlog.h>

#include <string_view>

namespace boxpp::detail
{

namespace
{

/// Whether the WebSocket server `server` logs its replies (its `log_response`).
bool logsResponses(const BaseService& service, std::string_view server) noexcept
{
  const WsSettings::CPtr settings = service.getWsSettings(server);
  return settings && settings->log_response().value_or(false);
}

/// The validator's message without the line breaks it ends with.
std::string withoutTrailingLineBreaks(std::string text) noexcept
{
  while (lastOf(text) != nullptr && (*lastOf(text) == '\n' || *lastOf(text) == '\r'))
  {
    text.pop_back();
  }
  return text;
}

} // namespace

void replyWsInvalidData(
  BaseService& service, const WsRoute& route, const WsServer::WsConnectionHdl& connection, const WsMessage& message, std::string error) noexcept
{
  const std::string reason = withoutTrailingLineBreaks(std::move(error));
  spdlog::warn("[ws] {} invalid data: {}", route.label, reason);
  service.getWsServer(route.server).replyError(connection, message, 400, reason);
}

void replyWsError(BaseService& service,
                  const WsRoute& route,
                  const WsServer::WsConnectionHdl& connection,
                  const WsMessage& message,
                  const std::int32_t code,
                  const std::string& error) noexcept
{
  if (logsResponses(service, route.server))
  {
    spdlog::info("[ws] {} error {}: {}", route.label, code, error);
  }
  service.getWsServer(route.server).replyError(connection, message, code, error);
}

void replyWsData(BaseService& service,
                 const WsRoute& route,
                 const WsServer::WsConnectionHdl& connection,
                 const WsMessage& message,
                 const WriteResult<std::string>& written,
                 const double handlerMilliseconds) noexcept
{
  if (!written.data)
  {
    spdlog::error("[ws] {} reply: {}", route.label, written.error.value_or("nothing written"));
    service.getWsServer(route.server).replyError(connection, message, 500, "internal error");
    return;
  }
  const std::string body = injectDebugData(*written.data, handlerMilliseconds);
  if (logsResponses(service, route.server))
  {
    spdlog::info("[ws] {} reply data={}", route.label, bodyPreview(body));
  }
  service.getWsServer(route.server).reply(connection, message, body);
}

} // namespace boxpp::detail
