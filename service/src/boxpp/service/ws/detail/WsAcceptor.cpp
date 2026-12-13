#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include <boost/beast/core/error.hpp>
#include <boxpp/service/ws/WsServer.hpp>
#include <boxpp/service/ws/detail/WsAcceptor.hpp>
#include <boxpp/service/ws/detail/WsSession.hpp>

namespace boxpp::detail
{

WsAcceptor::WsAcceptor() noexcept = default;

WsAcceptor::~WsAcceptor() noexcept = default;

std::optional<std::string> WsAcceptor::listen(const std::uint16_t port) noexcept
{
  // Asio's error_code overloads: a port in use is an error, never an exception.
  const boost::asio::ip::tcp::endpoint endpoint(boost::asio::ip::tcp::v4(), port);
  boost::system::error_code error;
  boost::asio::ip::tcp::acceptor& acceptor = acceptor_.emplace(ioContext_);
  acceptor.open(endpoint.protocol(), error);
  if (!error)
  {
    acceptor.set_option(boost::asio::ip::tcp::acceptor::reuse_address(true), error);
  }
  if (!error)
  {
    acceptor.bind(endpoint, error);
  }
  if (!error)
  {
    acceptor.listen(boost::asio::socket_base::max_listen_connections, error);
  }
  if (error)
  {
    acceptor_.reset();
    return error.message();
  }
  return std::nullopt;
}

void WsAcceptor::acceptConnections(WsServer& server) noexcept
{
  if (!acceptor_)
  {
    return;
  }
  acceptor_->async_accept(ioContext_,
                          [this, &server](const boost::beast::error_code error, boost::asio::ip::tcp::socket socket)
                          {
                            if (!error)
                            {
                              const std::shared_ptr<WsSession> session = std::make_shared<WsSession>(std::move(socket), &server);
                              std::thread(
                                [session]()
                                {
                                  session->run();
                                })
                                .detach();
                            }
                            if (server.running_)
                            {
                              acceptConnections(server);
                            }
                          });
}

void WsAcceptor::run() noexcept
{
  ioContext_.run();
}

void WsAcceptor::stop() noexcept
{
  ioContext_.stop();
}

} // namespace boxpp::detail
