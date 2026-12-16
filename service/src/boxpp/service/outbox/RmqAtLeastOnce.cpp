#include "generated/cpp/boxpp/NewOutboxCallDataValidator.hpp"

#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/outbox/RmqAtLeastOnce.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

RmqAtLeastOnce::RmqAtLeastOnce(OutboxWriter& writer, std::string connection, std::optional<std::string> orderingKey) noexcept
  : writer_(writer)
  , connection_(std::move(connection))
  , orderingKey_(std::move(orderingKey))
{
}

std::optional<ServiceError> RmqAtLeastOnce::publish(const std::string& exchange, const std::string& routingKey, const std::string& message) const noexcept
{
  const nlohmann::json request = {
    {"exchange", exchange},
    {"routing_key", routingKey},
    {"message", message},
  };
  const CreateResult<NewOutboxCallData> call = NewOutboxCallDataValidator::create(NewOutboxCallData::Fields{
    .client       = clientOf(connection_),
    .endpoint     = "publish",
    .request      = request.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
    .ordering_key = orderingKey_,
  });
  if (!call.model)
  {
    return internal("a publish on " + connection_ + " isn't a call: " + call.error.value_or("refused"));
  }

  return writer_.writeCall(*call.model);
}

std::string RmqAtLeastOnce::clientOf(const std::string& connection) noexcept
{
  return "rmq/" + connection;
}

} // namespace boxpp
