#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <boxpp/service/rmq/RmqDiscriminator.hpp>
#include <boxpp/service/rmq/RmqDispatch.hpp>
#include <boxpp/service/rmq/RmqRouteBinding.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

/// The routes of `queue` by their family field's value. A response's exchange must exist before
/// the first publish (publishing to a missing exchange closes the channel, and the queue's consumer
/// with it), so each route's response exchange is declared here.
std::map<std::string, RmqRoute> routesOfQueue(BaseService& service, const std::vector<RmqRoute>& routes, const RmqQueueDef& queue) noexcept
{
  std::map<std::string, RmqRoute> byValue;
  for (const RmqRoute& route : routes)
  {
    if (route.connection != queue.connection || route.queue != queue.queue)
    {
      continue;
    }

    byValue.insert_or_assign(route.discriminator, route);
    if (!route.responseExchange.empty())
    {
      service.getRmq(route.responseConnection).declareExchange(route.responseExchange, "topic");
    }
  }

  return byValue;
}

/// Runs the route of one message of `queue`, or nacks the message when it has none.
void dispatchRmqMessage(BaseService& service,
                        const RmqQueueDef& queue,
                        const std::map<std::string, RmqRoute>& routes,
                        const std::string& body,
                        const std::uint64_t deliveryTag) noexcept
{
  std::string value; // the family field's value; "" for a one-message queue
  if (!queue.field.empty())
  {
    const RmqDiscriminator discriminator = rmqDiscriminator(body, queue.field);
    if (!discriminator.value)
    {
      spdlog::warn("[rmq] {}: {} — nacked", queue.queue, discriminator.error);
      service.getRmq(queue.connection).nack(deliveryTag, /*requeue=*/false);
      return;
    }

    value = *discriminator.value;
  }

  const auto route = routes.find(value);
  if (route == routes.end())
  {
    spdlog::warn("[rmq] {}: no message with {} {} — nacked", queue.queue, queue.field, value);
    service.getRmq(queue.connection).nack(deliveryTag, /*requeue=*/false);
    return;
  }

  route->second.handler(service, route->second, body, deliveryTag);
}

} // namespace

void bindRmqRoutes(BaseService& service, const std::vector<RmqRoute>& routes, const std::vector<RmqQueueDef>& queues) noexcept
{
  for (const RmqQueueDef& queue : queues)
  {
    RmqClient& client = service.getRmq(queue.connection);
    client.declareQueue(queue.queue, /*durable=*/true);
    for (const auto& [exchange, routingKey] : queue.bindings)
    {
      client.declareExchange(exchange, "topic");
      client.bindQueue(queue.queue, exchange, routingKey);
    }

    const std::map<std::string, RmqRoute> queueRoutes = routesOfQueue(service, routes, queue);
    if (queueRoutes.empty())
    {
      spdlog::error("[rmq] queue {} has no handler — every message will be nacked", queue.queue);
    }

    client.consume(queue.queue,
                   [&service, queue, queueRoutes](const std::string& body, const std::string& /*routingKey*/, const std::uint64_t deliveryTag)
                   {
                     dispatchRmqMessage(service, queue, queueRoutes, body, deliveryTag);
                   });
  }
}

} // namespace boxpp
