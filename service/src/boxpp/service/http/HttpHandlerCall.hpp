#pragma once

#include <boxpp/service/http/HttpRequest.hpp>
#include <boxpp/service/http/HttpResponse.hpp>
#include <pistache/http.h>

namespace boxpp
{

/// Runs a BOXPP_HTTP handler, after authorization and validation, and sends what it answers:
/// handler() runs inside guardHandler and is timed; its Result (the endpoint's generated
/// HttpResponse) is sent with debug_data added to a JSON object body, and logged by its status's
/// flag. A handler that throws is answered with boxpp's 500 JSON Error.
template<typename Result, typename Handler>
void callHttpHandler(const HttpRequest& req, Pistache::Http::ResponseWriter& res, Handler&& handler) noexcept;

namespace detail
{

// The responses callHttpHandler sends, compiled once.

/// Sends the handler's response; debug_data is added to a JSON body.
void sendHttpResult(Pistache::Http::ResponseWriter& res, const HttpResponse& result, double handlerMilliseconds) noexcept;

/// Sends the 500 of a handler that threw.
void sendHttpHandlerFailure(Pistache::Http::ResponseWriter& res, double handlerMilliseconds) noexcept;

} // namespace detail

} // namespace boxpp

#include <boxpp/service/http/HttpHandlerCall.tpp>
