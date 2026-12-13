#include <memory>
#include <optional>
#include <thread>
#include <variant>

#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>
#include <boxpp/service/ws/WsServer.hpp>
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
  explicit WsSession(Tcp::socket socket, WsServer* server) noexcept : ws_(std::move(socket)), server_(server)
  {
    beast::error_code ec;
    const auto ep = ws_.next_layer().remote_endpoint(ec);
    remoteIp_     = ec ? "unknown" : ep.address().to_string();
  }

  void run() noexcept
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

  void send(const std::string& msg) noexcept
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

std::string boxpp::WsServer::getRemoteIp(const WsConnectionHdl& hdl) noexcept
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

  void doAccept(WsServer* server) noexcept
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

WsServer::WsServer(WsSettings::CPtr settings) noexcept : settings_(std::move(settings)), impl_(std::make_unique<Impl>())
{
}

WsServer::~WsServer() noexcept
{
  stop();
}

void WsServer::registerHandler(const std::string& path, const uint32_t typeId, MessageCallback handler) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  handlers_.try_emplace(path).first->second.insert_or_assign(typeId, std::move(handler));
}

bool WsServer::hasPath(const std::string& path) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  return handlers_.count(path) > 0;
}

void WsServer::dispatch(const WsConnectionHdl& hdl, const std::string& path, const std::string& text) noexcept
{
  const auto parsed = parseWsEnvelope(text);
  if (const auto* bad = std::get_if<WsEnvelopeError>(&parsed))
  {
    spdlog::warn("[ws] {} from {}: invalid message: {}", path, getRemoteIp(hdl), bad->message);
    send(hdl, wsError(bad->typeId, bad->id, 400, bad->message));
    return;
  }
  const WsMessage* const parsedMessage = std::get_if<WsMessage>(&parsed);
  if (parsedMessage == nullptr)
  {
    return;
  }
  const WsMessage& message = *parsedMessage;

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

bool WsServer::start() noexcept
{
  // Asio's error_code overloads: a port in use is an error, never an exception.
  auto& ioc = impl_->ioc;
  const Tcp::endpoint ep(Tcp::v4(), settings_->port());
  boost::system::error_code ec;
  impl_->acceptor.emplace(ioc);
  auto& acceptor = *impl_->acceptor;
  acceptor.open(ep.protocol(), ec);
  if (!ec)
  {
    acceptor.set_option(Tcp::acceptor::reuse_address(true), ec);
  }
  if (!ec)
  {
    acceptor.bind(ep, ec);
  }
  if (!ec)
  {
    acceptor.listen(asio::socket_base::max_listen_connections, ec);
  }
  if (ec)
  {
    spdlog::error("Failed to start WebSocket server on port {}: {}", settings_->port(), ec.message());
    impl_->acceptor.reset();
    return false;
  }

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

void WsServer::stop() noexcept
{
  if (!running_)
  {
    return;
  }
  running_ = false;
  impl_->ioc.stop();
  if (serverThread_.joinable())
  {
    serverThread_.join();
  }
  spdlog::info("WebSocket server stopped");
}

void WsServer::send(const WsConnectionHdl hdl, const std::string& message) noexcept
{
  if (hdl)
  {
    hdl->send(message);
  }
}

void WsServer::reply(WsConnectionHdl hdl, const WsMessage& to, const std::string& dataJson) noexcept
{
  send(std::move(hdl), wsReply(to, dataJson));
}

void WsServer::replyError(WsConnectionHdl hdl, const WsMessage& to, std::int32_t code, const std::string& message) noexcept
{
  send(std::move(hdl), wsError(to.typeId, to.id, code, message));
}

} // namespace boxpp
