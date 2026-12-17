#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/model/ModelValidator.hpp>
#include <boxpp/model/WriteResult.hpp>
#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/HandlerTiming.hpp>
#include <boxpp/service/ModelFromJson.hpp>
#include <boxpp/service/ModelSerialization.hpp>
#include <boxpp/service/rmq/RmqHandlerCall.hpp>

namespace boxpp
{

template<typename Model, typename Validator, typename Response, typename ResponseValidator, typename Handler>
void callRmqHandler(BaseService& service, const RmqRoute& route, const std::string& body, const std::uint64_t deliveryTag, Handler&& handler) noexcept
{
  const CreateResult<Model> message = modelFromJson<Model, Validator>(body);
  if (message.error)
  {
    detail::nackRmqMessage(service, route, deliveryTag, *message.error, /*requeue=*/false);
    return;
  }

  const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
  const RmqResult<Response> result                  = guardHandler(
    "rmq",
    route.label,
    [&handler, &message]()
    {
      return handler(message.model);
    },
    [](const std::string& what) noexcept
    {
      return RmqResult<Response>::makeError("uncaught exception: " + what);
    });

  finishRmqMessage<Response, ResponseValidator>(service, route, result, deliveryTag, millisecondsSince(start));
}

template<typename Response, typename ResponseValidator>
void finishRmqMessage(
  BaseService& service, const RmqRoute& route, const RmqResult<Response>& result, const std::uint64_t deliveryTag, const double handlerMilliseconds) noexcept
{
  if (result.isError())
  {
    detail::nackRmqMessage(service, route, deliveryTag, result.getError().value_or(""), result.shouldRequeue());
    return;
  }

  const bool ownTarget                  = result.getStrategy() == RmqResult<Response>::Strategy::Publish;
  const std::shared_ptr<Response> model = result.getModel();
  // The response is JSON.
  const WriteResult<std::string> written = model ? serializeModel<Response, ResponseValidator>(*model, "application/json")
                                                 : WriteResult<std::string>{std::string("the handler returned no model"), std::nullopt, std::nullopt};
  detail::publishRmqResponse(service,
                             route,
                             deliveryTag,
                             ownTarget ? result.getExchange() : route.responseExchange,
                             ownTarget ? result.getRoutingKey() : route.responseRoutingKey,
                             written,
                             handlerMilliseconds);
}

} // namespace boxpp
