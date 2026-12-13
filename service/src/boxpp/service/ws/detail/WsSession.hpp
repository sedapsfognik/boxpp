#pragma once

#include <memory>
#include <string>

#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/flat_buffer.hpp>
#include <boost/beast/websocket/stream.hpp>

namespace boxpp
{
class WsServer;
} // namespace boxpp

namespace boxpp::detail
{

/// One WebSocket connection, handled synchronously on its own thread: the HTTP upgrade (refused
/// when the server serves nothing on the path), then every message it reads goes to
/// WsServer::dispatch. WsServer::WsConnectionHdl points at one.
class WsSession : public std::enable_shared_from_this<WsSession>
{
public:
  WsSession(boost::asio::ip::tcp::socket socket, WsServer* server) noexcept;

  /// Upgrades the connection and reads messages until the client goes away.
  void run() noexcept;

  /// Sends a text message; an error is logged.
  void send(const std::string& message) noexcept;

  /// The client's address, or "unknown".
  const std::string& remoteIp() const noexcept;

private:
  boost::beast::websocket::stream<boost::asio::ip::tcp::socket> websocket_;
  boost::beast::flat_buffer buffer_;
  WsServer* server_;
  std::string path_;
  std::string remoteIp_;
};

} // namespace boxpp::detail
