#pragma once

#include <settings/WsSettings.hpp>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace boxpp
{

// Forward-declared opaque session (defined in WsServer.cpp)
struct WsSession;

/**
 * @brief WebSocket server wrapper using Boost.Beast + Boost.Asio
 *
 * Listens on a configurable port. Incoming messages are dispatched to
 * registered per-path handlers. Responses are sent back to the originating
 * connection via send().
 *
 * Register handlers before calling start(). Thread-safe for send().
 */
class WsServer
{
public:
  using WsConnectionHdl = std::shared_ptr<WsSession>;
  using MessageCallback = std::function<void(WsConnectionHdl, const std::string&)>;

  explicit WsServer(WsSettings::CPtr settings);
  ~WsServer();

  WsServer(const WsServer&)            = delete;
  WsServer& operator=(const WsServer&) = delete;

  /**
   * @brief Register a message handler for a URL path (e.g. "/rng.deal.deck")
   * Must be called before start().
   */
  void registerHandler(const std::string& path, MessageCallback handler);

  /**
   * @brief Start accepting connections (non-blocking — runs in a background thread)
   */
  bool start();

  /**
   * @brief Stop the server and join the background thread
   */
  void stop();

  /**
   * @brief Send a text message to a specific connection
   */
  void send(WsConnectionHdl hdl, const std::string& message);

  /**
   * @brief Returns the remote IP address of a connection (captured at accept time).
   */
  static std::string getRemoteIp(const WsConnectionHdl& hdl);

private:
  friend struct WsSession;

  MessageCallback findHandler(const std::string& path);

  WsSettings::CPtr                       settings_;
  std::mutex                             mutex_;
  std::map<std::string, MessageCallback> handlers_;
  std::atomic<bool>                      running_{false};
  std::thread                            serverThread_;

  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace boxpp
