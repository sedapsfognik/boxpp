#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <boxpp/service/ws/WsMessage.hpp>
#include <settings/WsSettings.hpp>

namespace boxpp
{

namespace detail
{
class WsAcceptor;
class WsSession;
} // namespace detail

/**
 * @brief A WebSocket server on Boost.Beast and Boost.Asio
 *
 * One per `resources.websocket` name, on its own port; clients connect to
 * ws://host:port/<name> (`ws/<name>/<Model>` in the spec). A connection to
 * any other path is refused at the handshake. Every message is an envelope
 * (WsEnvelope.hpp) whose type_id selects the handler; replies carry the same
 * type_id and id. Malformed messages and unknown type_ids get an error reply.
 *
 * Register handlers before calling start().
 */
class WsServer
{
public:
  /// One client connection: what a handler replies to.
  using WsConnectionHdl = std::shared_ptr<detail::WsSession>;
  using MessageCallback = std::function<void(WsConnectionHdl, const WsMessage&)>;

  explicit WsServer(WsSettings::CPtr settings) noexcept;
  ~WsServer() noexcept;

  WsServer(const WsServer&)            = delete;
  WsServer& operator=(const WsServer&) = delete;

  /// Registers the handler of one message type: the server's path ("/public") and the message's
  /// type_id. Must be called before start().
  void registerHandler(const std::string& path, std::uint32_t typeId, MessageCallback handler) noexcept;

  /// Whether any message type is registered on this path.
  bool hasPath(const std::string& path) noexcept;

  /// Starts accepting connections on a background thread (non-blocking); false (logged) when the
  /// port can't be bound.
  bool start() noexcept;

  /// Stops the server and joins the background thread.
  void stop() noexcept;

  /// Sends a text message to one connection.
  void send(WsConnectionHdl connection, const std::string& message) noexcept;

  /// Replies to a message: its type_id and id, and the data (JSON text of the reply model).
  void reply(WsConnectionHdl connection, const WsMessage& to, const std::string& dataJson) noexcept;

  /// Replies to a message with an error {code, message}.
  void replyError(WsConnectionHdl connection, const WsMessage& to, std::int32_t code, const std::string& message) noexcept;

  /// The remote IP address of a connection (captured when it was accepted).
  static std::string getRemoteIp(const WsConnectionHdl& connection) noexcept;

private:
  friend class detail::WsAcceptor;
  friend class detail::WsSession;

  /// Parses the envelope and runs the path's handler for its type_id, or replies with an error.
  void dispatch(const WsConnectionHdl& connection, const std::string& path, const std::string& text) noexcept;

  /// The handler of `typeId` on `path`; empty when there is none.
  MessageCallback handlerOf(const std::string& path, std::uint32_t typeId) noexcept;

  WsSettings::CPtr settings_;
  std::mutex mutex_;
  std::map<std::string, std::map<std::uint32_t, MessageCallback>> handlers_; // path → type_id → handler
  std::atomic<bool> running_{false};
  std::thread serverThread_;
  std::unique_ptr<detail::WsAcceptor> acceptor_;
};

} // namespace boxpp
