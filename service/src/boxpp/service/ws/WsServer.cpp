#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <variant>

#include <boxpp/service/ws/WsEnvelope.hpp>
#include <boxpp/service/ws/WsServer.hpp>
#include <boxpp/service/ws/detail/WsAcceptor.hpp>
#include <boxpp/service/ws/detail/WsSession.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

WsServer::WsServer(WsSettings::CPtr settings) noexcept : settings_(std::move(settings)), acceptor_(std::make_unique<detail::WsAcceptor>())
{
}

WsServer::~WsServer() noexcept
{
  stop();
}

void WsServer::registerHandler(const std::string& path, const std::uint32_t typeId, MessageCallback handler) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  handlers_.try_emplace(path).first->second.insert_or_assign(typeId, std::move(handler));
}

bool WsServer::hasPath(const std::string& path) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  return handlers_.count(path) > 0;
}

bool WsServer::start() noexcept
{
  const std::optional<std::string> error = acceptor_->listen(settings_->port());
  if (error)
  {
    spdlog::error("Failed to start WebSocket server on port {}: {}", settings_->port(), *error);
    return false;
  }

  acceptor_->acceptConnections(*this);

  running_      = true;
  serverThread_ = std::thread(
    [this]()
    {
      acceptor_->run();
    });

  spdlog::info("[ws] server listening on port {}", settings_->port());
  return true;
}

void WsServer::stop() noexcept
{
  if (!running_)
  {
    return;
  }
  running_ = false;
  acceptor_->stop();
  if (serverThread_.joinable())
  {
    serverThread_.join();
  }
  spdlog::info("WebSocket server stopped");
}

void WsServer::send(const WsConnectionHdl connection, const std::string& message) noexcept
{
  if (connection)
  {
    connection->send(message);
  }
}

void WsServer::reply(WsConnectionHdl connection, const WsMessage& to, const std::string& dataJson) noexcept
{
  send(std::move(connection), wsReply(to, dataJson));
}

void WsServer::replyError(WsConnectionHdl connection, const WsMessage& to, const std::int32_t code, const std::string& message) noexcept
{
  send(std::move(connection), wsError(to.typeId, to.id, code, message));
}

std::string WsServer::getRemoteIp(const WsConnectionHdl& connection) noexcept
{
  if (!connection)
  {
    return "unknown";
  }
  return connection->remoteIp();
}

void WsServer::dispatch(const WsConnectionHdl& connection, const std::string& path, const std::string& text) noexcept
{
  const std::variant<WsMessage, WsEnvelopeError> parsed = parseWsEnvelope(text);
  if (const WsEnvelopeError* const invalid = std::get_if<WsEnvelopeError>(&parsed))
  {
    spdlog::warn("[ws] {} from {}: invalid message: {}", path, getRemoteIp(connection), invalid->message);
    send(connection, wsError(invalid->typeId, invalid->id, 400, invalid->message));
    return;
  }
  const WsMessage* const message = std::get_if<WsMessage>(&parsed);
  if (message == nullptr)
  {
    return;
  }

  const MessageCallback handler = handlerOf(path, message->typeId);
  if (!handler)
  {
    spdlog::warn("[ws] {} from {}: unknown type_id {}", path, getRemoteIp(connection), message->typeId);
    replyError(connection, *message, 404, "no message type " + std::to_string(message->typeId) + " on " + path);
    return;
  }
  handler(connection, *message);
}

WsServer::MessageCallback WsServer::handlerOf(const std::string& path, const std::uint32_t typeId) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  const auto server = handlers_.find(path);
  if (server == handlers_.end())
  {
    return nullptr;
  }
  const auto handler = server->second.find(typeId);
  if (handler == server->second.end())
  {
    return nullptr;
  }
  return handler->second;
}

} // namespace boxpp
