#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>

namespace boxpp
{
class WsServer;
} // namespace boxpp

namespace boxpp::detail
{

/// The listening socket of a WsServer and the Asio loop that accepts its connections. Each
/// accepted connection gets a WsSession on its own thread. WsServer keeps it behind a pointer, so
/// a file that includes WsServer.hpp does not compile Asio.
class WsAcceptor
{
public:
  WsAcceptor() noexcept  = default;
  ~WsAcceptor() noexcept = default;

  WsAcceptor(const WsAcceptor&)            = delete;
  WsAcceptor& operator=(const WsAcceptor&) = delete;

  /// Opens, binds and listens on `port` (any address); the error when it can't (a port in use).
  std::optional<std::string> listen(std::uint16_t port) noexcept;

  /// Accepts connections for `server` while it runs: each one gets a WsSession on its own thread.
  void acceptConnections(WsServer& server) noexcept;

  /// Runs the Asio loop until stop(); blocks.
  void run() noexcept;

  void stop() noexcept;

private:
  boost::asio::io_context ioContext_;
  std::optional<boost::asio::ip::tcp::acceptor> acceptor_;
};

} // namespace boxpp::detail
