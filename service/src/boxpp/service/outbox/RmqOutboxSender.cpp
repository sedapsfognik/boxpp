#include <utility>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/outbox/Deliveries.hpp>
#include <boxpp/service/outbox/RmqAtLeastOnce.hpp>
#include <boxpp/service/outbox/RmqOutboxSender.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

namespace
{

std::optional<std::string> textAt(const nlohmann::json& object, const char* key) noexcept
{
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string())
  {
    return std::nullopt;
  }

  return found->get<std::string>();
}

} // namespace

RmqOutboxSender::RmqOutboxSender(const BaseService& service, std::string connection) noexcept : service_(service), connection_(std::move(connection))
{
}

std::string RmqOutboxSender::client() const noexcept
{
  return RmqAtLeastOnce::clientOf(connection_);
}

Delivery RmqOutboxSender::send(const OutboxCallData& call) const noexcept
{
  const nlohmann::json request = nlohmann::json::parse(call.request(), nullptr, false);
  if (call.endpoint() != "publish" || !request.is_object())
  {
    return refused("not a publish: " + call.endpoint());
  }

  const std::optional<std::string> exchange   = textAt(request, "exchange");
  const std::optional<std::string> routingKey = textAt(request, "routing_key");
  const std::optional<std::string> message    = textAt(request, "message");
  if (!exchange || !routingKey || !message)
  {
    return refused("a publish without its exchange, routing key or message");
  }

  return service_.getRmq(connection_).publish(*exchange, *routingKey, *message) ? delivered() : retry("RabbitMQ didn't take it");
}

} // namespace boxpp
