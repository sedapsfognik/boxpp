#include <memory>
#include <optional>
#include <thread>
#include <variant>

#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>
#include <boxpp/service/WsServer.hpp>
#include <spdlog/spdlog.h>

namespace beast     = boost::beast;
namespace http      = beast::http;
namespace websocket = beast::websocket;
namespace asio      = boost::asio;
using Tcp           = asio::ip::tcp;

namespace boxpp
{

// ---------------------------------------------------------------------------
// WsSession — handles one WebSocket connection synchronously in its own thread
// ---------------------------------------------------------------------------

class WsSession : public std::enable_shared_from_this<WsSession>
{
public:
  explicit WsSession(Tcp::socket socket, WsServer* server) : ws_(std::move(socket)), server_(server)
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
    beast::flat_buffer hbuf;
    http::read(ws_.next_layer(), hbuf, req, ec);
    if (ec)
    {
      return;
    }

    path_ = std::string(req.target());
    if (const auto q = path_.find('?'); q != std::string::npos)
    {
      path_.erase(q);
    }
    if (!server_->hasPath(path_))
    {
      // Nothing is served here: refuse the upgrade instead of accepting a connection
      // whose every message would be rejected.
      http::response<http::string_body> res{http::status::not_found, req.version()};
      res.set(http::field::content_type, "text/plain");
      res.body() = "no WebSocket endpoint at " + path_;
      res.prepare_payload();
      http::write(ws_.next_layer(), res, ec);
      spdlog::warn("[ws] refused a connection from {} to {}: nothing is served there", remoteIp_, path_);
      return;
    }

    // Complete the WebSocket handshake
    ws_.set_option(websocket::stream_base::timeout::suggested(beast::role_type::server));
    ws_.accept(req, ec);
    if (ec)
    {
      return;
    }

    // Message loop
    while (true)
    {
      buffer_.clear();
      ws_.read(buffer_, ec);
      if (ec)
      {
        break;
      }

      server_->dispatch(shared_from_this(), path_, beast::buffers_to_string(buffer_.data()));
    }
  }

  void send(const std::string& msg)
  {
    beast::error_code ec;
    ws_.write(asio::buffer(msg), ec);
    if (ec)
    {
      spdlog::error("WsSession::send error: {}", ec.message());
    }
  }

  const std::string& remoteIp() const noexcept
  {
    return remoteIp_;
  }

private:
  websocket::stream<Tcp::socket> ws_;
  beast::flat_buffer buffer_;
  WsServer* server_;
  std::string path_;
  std::string remoteIp_;
};

std::string boxpp::WsServer::getRemoteIp(const WsConnectionHdl& hdl)
{
  if (!hdl)
  {
    return "unknown";
  }
  return hdl->remoteIp();
}

// ---------------------------------------------------------------------------
// WsServer::Impl — io_context + acceptor
// ---------------------------------------------------------------------------

struct WsServer::Impl
{
  asio::io_context ioc;
  std::optional<Tcp::acceptor> acceptor;

  void doAccept(WsServer* server)
  {
    acceptor->async_accept(ioc,
                           [this, server](beast::error_code ec, Tcp::socket socket)
                           {
                             if (!ec)
                             {
                               const auto session = std::make_shared<WsSession>(std::move(socket), server);
                               std::thread(
                                 [session]()
                                 {
                                   session->run();
                                 })
                                 .detach();
                             }
                             if (server->running_)
                             {
                               doAccept(server);
                             }
                           });
  }
};

// ---------------------------------------------------------------------------
// WsServer
// ---------------------------------------------------------------------------

WsServer::WsServer(WsSettings::CPtr settings) : settings_(std::move(settings)), impl_(std::make_unique<Impl>())
{
}

WsServer::~WsServer()
{
  stop();
}

void WsServer::registerHandler(const std::string& path, const uint32_t typeId, MessageCallback handler)
{
  const std::lock_guard<std::mutex> lock(mutex_);
  handlers_[path][typeId] = std::move(handler);
}

bool WsServer::hasPath(const std::string& path)
{
  const std::lock_guard<std::mutex> lock(mutex_);
  return handlers_.count(path) > 0;
}

void WsServer::dispatch(const WsConnectionHdl& hdl, const std::string& path, const std::string& text)
{
  const auto parsed = parseWsEnvelope(text);
  if (const auto* bad = std::get_if<WsEnvelopeError>(&parsed))
  {
    spdlog::warn("[ws] {} from {}: invalid message: {}", path, getRemoteIp(hdl), bad->message);
    send(hdl, wsError(bad->typeId, bad->id, 400, bad->message));
    return;
  }
  const auto& message = std::get<WsMessage>(parsed);

  const MessageCallback handler = [&]() -> MessageCallback
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto server = handlers_.find(path);
    if (server == handlers_.end())
    {
      return nullptr;
    }
    const auto it = server->second.find(message.typeId);
    if (it == server->second.end())
    {
      return nullptr;
    }
    return it->second;
  }();
  if (!handler)
  {
    spdlog::warn("[ws] {} from {}: unknown type_id {}", path, getRemoteIp(hdl), message.typeId);
    replyError(hdl, message, 404, "no message type " + std::to_string(message.typeId) + " on " + path);
    return;
  }
  handler(hdl, message);
}

bool WsServer::start()
{
  try
  {
    auto& ioc = impl_->ioc;
    const Tcp::endpoint ep(Tcp::v4(), settings_->port());
    impl_->acceptor.emplace(ioc, ep);
    impl_->acceptor->set_option(Tcp::acceptor::reuse_address(true));
    impl_->acceptor->listen(asio::socket_base::max_listen_connections);

    impl_->doAccept(this);

    running_      = true;
    serverThread_ = std::thread(
      [this]()
      {
        impl_->ioc.run();
      });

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
  {
    return;
  }
  running_ = false;
  try
  {
    impl_->ioc.stop();
  }
  catch (const std::exception& e)
  {
    spdlog::error("WsServer::stop error: {}", e.what());
  }
  if (serverThread_.joinable())
  {
    serverThread_.join();
  }
  spdlog::info("WebSocket server stopped");
}

void WsServer::send(const WsConnectionHdl hdl, const std::string& message)
{
  if (hdl)
  {
    hdl->send(message);
  }
}

void WsServer::reply(WsConnectionHdl hdl, const WsMessage& to, const std::string& dataJson)
{
  send(std::move(hdl), wsReply(to, dataJson));
}

void WsServer::replyError(WsConnectionHdl hdl, const WsMessage& to, std::int32_t code, const std::string& message)
{
  send(std::move(hdl), wsError(to.typeId, to.id, code, message));
}

} // namespace boxpp
