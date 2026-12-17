#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/model/ModelValidator.hpp>
#include <boxpp/model/WriteResult.hpp>
#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/HandlerTiming.hpp>
#include <boxpp/service/ModelFromJson.hpp>
#include <boxpp/service/ModelSerialization.hpp>
#include <boxpp/service/ws/WsHandlerCall.hpp>
#include <boxpp/service/ws/WsResult.hpp>
#include <boxpp/service/ws/WsRoute.hpp>

#include <string_view>

namespace boxpp
{

template<typename Model, typename Validator, typename Response, typename ResponseValidator, typename Handler>
void callWsHandler(BaseService& service, const WsRoute& route, const WsServer::Connection& connection, const WsMessage& message, Handler&& handler) noexcept
{
  const CreateResult<Model> data = modelFromJson<Model, Validator>(message.data);
  if (data.error)
  {
    detail::replyWsInvalidData(service, route, connection, message, *data.error);
    return;
  }

  const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
  const WsResult<Response> result                   = guardHandler(
    "ws",
    route.label,
    [&handler, &data]()
    {
      return handler(data.model);
    },
    [](const std::string& /*what*/) noexcept
    {
      return WsResult<Response>::makeError("internal error", 500); // the exception text is logged, never sent
    });

  const double handlerMilliseconds = millisecondsSince(start);

  if (result.isError())
  {
    detail::replyWsError(service, route, connection, message, result.getCode(), result.getError().value_or(""));
    return;
  }

  const std::shared_ptr<Response> model = result.getModel();
  // A reply is JSON, like the envelope it goes in.
  const WriteResult<std::string> written = model ? serializeModel<Response, ResponseValidator>(*model, "application/json")
                                                 : WriteResult<std::string>{std::string("the handler returned no model"), std::nullopt, std::nullopt};
  detail::replyWsData(service, route, connection, message, written, handlerMilliseconds);
}

} // namespace boxpp
