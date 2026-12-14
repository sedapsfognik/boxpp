#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace boxpp
{

class BaseService;

/// One message a service consumes (`rmq/<connection>/<queue>/<Model>` in its spec), as BOXPP_RMQ
/// registers it (RmqRouteMacros.hpp) and bindRmqRoutes (RmqRouteBinding.hpp) consumes it.
struct RmqRoute
{
  std::string connection;         ///< the resources.rabbitmq name
  std::string queue;              ///< the queue the message comes from
  std::string discriminator;      ///< the family field's value as JSON; "" for a one-message queue
  std::string label;              ///< "queue/Model", for the logs
  std::string responseConnection; ///< the connection the response is published on; "" without a response
  std::string responseExchange;   ///< declared at setup, like a binding's exchange; "" without a response
  std::string responseRoutingKey; ///< "" without a response
  /// Runs the handler on a message's body and acks or nacks it (boxpp::callRmqHandler); gets its
  /// own route.
  std::function<void(BaseService& service, const RmqRoute& route, const std::string& body, std::uint64_t deliveryTag)> handler;
};

} // namespace boxpp
