#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>
#include <boxpp/service/ws/WsServer.hpp>
#include <boxpp/service/ws/detail/WsSession.hpp>
#include <spdlog/spdlog.h>

namespace boxpp::detail
{

namespace
{

/// The address of the peer, or "unknown" when the socket can't tell.
std::string remoteAddressOf(const boost::asio::ip::tcp::socket& socket) noexcept
{
  boost::beast::error_code error;
  const boost::asio::ip::tcp::endpoint endpoint = socket.remote_endpoint(error);
  return error ? std::string("unknown") : endpoint.address().to_string();
}

/// The request target without its query string: the path the client connects to.
std::string pathOf(const boost::beast::http::request<boost::beast::http::string_body>& request) noexcept
{
  std::string path(request.target());
  const std::uint64_t query = path.find('?');
  if (query != std::string::npos)
  {
    path.erase(query);
  }

  return path;
}

} // namespace

WsSession::WsSession(boost::asio::ip::tcp::socket socket, WsServer* server) noexcept
  : websocket_(std::move(socket))
  , server_(server)
  , remoteIp_(remoteAddressOf(websocket_.next_layer()))
{
}

void WsSession::run() noexcept
{
  boost::beast::error_code error;

  // Read the HTTP upgrade request to learn the path.
  boost::beast::http::request<boost::beast::http::string_body> upgrade;
  boost::beast::flat_buffer upgradeBuffer;
  boost::beast::http::read(websocket_.next_layer(), upgradeBuffer, upgrade, error);
  if (error)
  {
    return;
  }

  path_ = pathOf(upgrade);
  if (!server_->hasPath(path_))
  {
    // Nothing is served here: refuse the upgrade instead of accepting a connection
    // whose every message would be rejected.
    boost::beast::http::response<boost::beast::http::string_body> refusal{boost::beast::http::status::not_found, upgrade.version()};
    refusal.set(boost::beast::http::field::content_type, "text/plain");
    refusal.body() = "no WebSocket endpoint at " + path_;
    refusal.prepare_payload();
    boost::beast::http::write(websocket_.next_layer(), refusal, error);
    spdlog::warn("[ws] refused a connection from {} to {}: nothing is served there", remoteIp_, path_);
    return;
  }

  websocket_.set_option(boost::beast::websocket::stream_base::timeout::suggested(boost::beast::role_type::server));
  websocket_.accept(upgrade, error);
  if (error)
  {
    return;
  }

  while (true)
  {
    buffer_.clear();
    websocket_.read(buffer_, error);
    if (error)
    {
      break;
    }

    server_->dispatch(shared_from_this(), path_, boost::beast::buffers_to_string(buffer_.data()));
  }
}

void WsSession::send(const std::string& message) noexcept
{
  boost::beast::error_code error;
  websocket_.write(boost::asio::buffer(message), error);
  if (error)
  {
    spdlog::error("WsSession::send error: {}", error.message());
  }
}

const std::string& WsSession::remoteIp() const noexcept
{
  return remoteIp_;
}

} // namespace boxpp::detail
