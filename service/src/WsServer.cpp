#include <boxpp/service/WsServer.hpp>

#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>

#include <spdlog/spdlog.h>

#include <memory>
#include <optional>
#include <thread>

namespace beast     = boost::beast;
namespace http      = beast::http;
namespace websocket = beast::websocket;
namespace asio      = boost::asio;
using tcp           = asio::ip::tcp;

namespace boxpp
{

// ---------------------------------------------------------------------------
// WsSession — handles one WebSocket connection synchronously in its own thread
// ---------------------------------------------------------------------------

struct WsSession : public std::enable_shared_from_this<WsSession>
{
  websocket::stream<tcp::socket> ws_;
  beast::flat_buffer             buffer_;
  WsServer*                      server_;
  std::string                    path_;
  std::string                    remoteIp_;

  explicit WsSession(tcp::socket socket, WsServer* server)
    : ws_(std::move(socket)), server_(server)
  {
    beast::error_code ec;
    const auto ep = ws_.next_layer().remote_endpoint(ec);
    remoteIp_     = ec ? "unknown" : ep.address().to_string();
  }

  void run()
  {
    beast::error_code ec;

    // Read the HTTP upgrade request to capture the target path
    http::request<http::string_body> req;
    beast::flat_buffer               hbuf;
    http::read(ws_.next_layer(), hbuf, req, ec);
    if (ec)
      return;

    path_ = std::string(req.target());

    // Complete the WebSocket handshake
    ws_.set_option(websocket::stream_base::timeout::suggested(beast::role_type::server));
    ws_.accept(req, ec);
    if (ec)
      return;

    // Message loop
    while (true)
    {
      buffer_.clear();
      ws_.read(buffer_, ec);
      if (ec)
        break;

      auto msg     = beast::buffers_to_string(buffer_.data());
      auto handler = server_->findHandler(path_);
      if (handler)
        handler(shared_from_this(), msg);
    }
  }

  void send(const std::string& msg)
  {
    beast::error_code ec;
    ws_.write(asio::buffer(msg), ec);
    if (ec)
      spdlog::error("WsSession::send error: {}", ec.message());
  }
};

std::string boxpp::WsServer::getRemoteIp(const WsConnectionHdl& hdl)
{
  if (!hdl) return "unknown";
  return hdl->remoteIp_;
}

// ---------------------------------------------------------------------------
// WsServer::Impl — io_context + acceptor
// ---------------------------------------------------------------------------

struct WsServer::Impl
{
  asio::io_context             ioc_;
  std::optional<tcp::acceptor> acceptor_;

  void doAccept(WsServer* server)
  {
    acceptor_->async_accept(
      ioc_,
      [this, server](beast::error_code ec, tcp::socket socket)
      {
        if (!ec)
        {
          auto session = std::make_shared<WsSession>(std::move(socket), server);
          std::thread([session]() { session->run(); }).detach();
        }
        if (server->running_)
          doAccept(server);
      });
  }
};

// ---------------------------------------------------------------------------
// WsServer
// ---------------------------------------------------------------------------

WsServer::WsServer(WsSettings::CPtr settings)
  : settings_(std::move(settings)), impl_(std::make_unique<Impl>())
{}

WsServer::~WsServer()
{
  stop();
}

void WsServer::registerHandler(const std::string& path, MessageCallback handler)
{
  std::lock_guard<std::mutex> lock(mutex_);
  handlers_[path] = std::move(handler);
}

WsServer::MessageCallback WsServer::findHandler(const std::string& path)
{
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = handlers_.find(path);
  if (it == handlers_.end())
  {
    spdlog::warn("No WS handler registered for path '{}'", path);
    return nullptr;
  }
  return it->second;
}

bool WsServer::start()
{
  try
  {
    auto& ioc = impl_->ioc_;
    tcp::endpoint ep(tcp::v4(), settings_->port());
    impl_->acceptor_.emplace(ioc, ep);
    impl_->acceptor_->set_option(tcp::acceptor::reuse_address(true));
    impl_->acceptor_->listen(asio::socket_base::max_listen_connections);

    impl_->doAccept(this);

    running_      = true;
    serverThread_ = std::thread([this]() { impl_->ioc_.run(); });

    spdlog::info("[ws] server listening on port {}", settings_->port());
    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Failed to start WebSocket server: {}", e.what());
    return false;
  }
}

void WsServer::stop()
{
  if (!running_)
    return;
  running_ = false;
  try
  {
    impl_->ioc_.stop();
  }
  catch (const std::exception& e)
  {
    spdlog::error("WsServer::stop error: {}", e.what());
  }
  if (serverThread_.joinable())
    serverThread_.join();
  spdlog::info("WebSocket server stopped");
}

void WsServer::send(WsConnectionHdl hdl, const std::string& message)
{
  if (hdl)
    hdl->send(message);
}

} // namespace boxpp
