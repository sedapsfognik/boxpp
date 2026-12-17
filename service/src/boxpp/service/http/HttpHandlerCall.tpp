#pragma once

#include <chrono>
#include <optional>
#include <string>

#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/HandlerTiming.hpp>
#include <boxpp/service/http/HttpHandlerCall.hpp>

namespace boxpp
{

template<typename Result, typename Handler>
void callHttpHandler(const HttpRequest& req, Pistache::Http::ResponseWriter& res, Handler&& handler) noexcept
{
  const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
  const std::optional<Result> result                = guardHandler(
    "http",
    req.path(),
    [&handler]() -> std::optional<Result>
    {
      return handler();
    },
    [](const std::string& /*what*/) noexcept
    {
      return std::optional<Result>(); // empty: the handler threw
    });

  const double handlerMilliseconds = millisecondsSince(start);
  if (result)
  {
    detail::sendHttpResult(res, *result, handlerMilliseconds);
  }
  else
  {
    detail::sendHttpHandlerFailure(res, handlerMilliseconds);
  }
}

} // namespace boxpp
