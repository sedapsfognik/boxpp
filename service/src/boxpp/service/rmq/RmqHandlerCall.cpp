#include <cstdint>
#include <string>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/DebugData.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <boxpp/service/rmq/RmqHandlerCall.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

template<>
void finishRmqMessage<void, void>(
  BaseService& service, const RmqRoute& route, const RmqAck& result, const std::uint64_t deliveryTag, const double /*handlerMilliseconds*/) noexcept
{
  if (result.isError())
  {
    detail::nackRmqMessage(service, route, deliveryTag, result.getError().value_or(""), result.shouldRequeue());
    return;
  }

  service.getRmq(route.connection).ack(deliveryTag);
}

namespace detail
{

void nackRmqMessage(BaseService& service, const RmqRoute& route, const std::uint64_t deliveryTag, const std::string& error, const bool requeue) noexcept
{
  spdlog::warn("[rmq] {}: {} — nacked{}", route.label, error, requeue ? " and requeued" : "");
  service.getRmq(route.connection).nack(deliveryTag, requeue);
}

void publishRmqResponse(BaseService& service,
                        const RmqRoute& route,
                        const std::uint64_t deliveryTag,
                        const std::string& exchange,
                        const std::string& routingKey,
                        const WriteResult<std::string>& written,
                        const double handlerMilliseconds) noexcept
{
  if (!written.data)
  {
    spdlog::error("[rmq] {}: {} — nacked", route.label, written.error.value_or("nothing written"));
    service.getRmq(route.connection).nack(deliveryTag, /*requeue=*/false);
    return;
  }

  service.getRmq(route.responseConnection).publish(exchange, routingKey, injectDebugData(*written.data, handlerMilliseconds));
  service.getRmq(route.connection).ack(deliveryTag);
}

} // namespace detail

} // namespace boxpp
