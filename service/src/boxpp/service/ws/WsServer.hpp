#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <boxpp/service/ws/WsEnvelope.hpp>
#include <settings/WsSettings.hpp>

namespace boxpp
{

// Forward-declared opaque session (defined in WsServer.cpp)
class WsSession;

/**
 * @brief WebSocket server wrapper using Boost.Beast + Boost.Asio
 *
 * One per `resources.websocket` name, on its own port; clients connect to
 * ws://host:port/<name> (`ws/<name>/<Model>` in the spec) — a connection to
 * any other path is refused at the handshake. Every message is an envelope
 * (WsEnvelope.hpp) whose type_id selects the handler; replies carry the same
 * type_id and id. Malformed messages and unknown type_ids get an error reply.
 *
 * Register handlers before calling start().
 */
class WsServer
{
public:
  using WsConnectionHdl = std::shared_ptr<WsSession>;
  using MessageCallback = std::function<void(WsConnectionHdl, const WsMessage&)>;

  explicit WsServer(WsSettings::CPtr settings) noexcept;
  ~WsServer() noexcept;

  WsServer(const WsServer&)            = delete;
  WsServer& operator=(const WsServer&) = delete;

  /**
   * @brief Register the handler of one message type: the server's path
   * ("/public") and the message's type_id. Must be called before start().
   */
  void registerHandler(const std::string& path, uint32_t typeId, MessageCallback handler) noexcept;

  /// Whether any message type is registered on this path.
  bool hasPath(const std::string& path) noexcept;

  /**
   * @brief Start accepting connections (non-blocking — runs in a background thread)
   */
  bool start() noexcept;

  /**
   * @brief Stop the server and join the background thread
   */
  void stop() noexcept;

  /**
   * @brief Send a text message to a specific connection
   */
  void send(WsConnectionHdl hdl, const std::string& message) noexcept;

  /// Reply to a message: its type_id and id, and the data (JSON text of the reply model).
  void reply(WsConnectionHdl hdl, const WsMessage& to, const std::string& dataJson) noexcept;

  /// Reply to a message with an error {code, message}.
  void replyError(WsConnectionHdl hdl, const WsMessage& to, std::int32_t code, const std::string& message) noexcept;

  /**
   * @brief Returns the remote IP address of a connection (captured at accept time).
   */
  static std::string getRemoteIp(const WsConnectionHdl& hdl) noexcept;

private:
  friend class WsSession;

  // Parses the envelope and runs the path's handler for its type_id, or
  // replies with an error.
  void dispatch(const WsConnectionHdl& hdl, const std::string& path, const std::string& text) noexcept;

  WsSettings::CPtr settings_;
  std::mutex mutex_;
  std::map<std::string, std::map<uint32_t, MessageCallback>> handlers_; // path → type_id → handler
  std::atomic<bool> running_{false};
  std::thread serverThread_;

  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace boxpp
