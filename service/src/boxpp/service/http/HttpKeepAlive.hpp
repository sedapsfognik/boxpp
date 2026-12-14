#pragma once

#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http.h>

namespace boxpp
{

/// Keeps the client's connection open for its next request, as HTTP/1.1 does by default.
/// Pistache (0.4.25) answers `Connection: Close` to every request without a Connection header, so
/// every client opened a new TCP connection per call: a request that sends no Connection header
/// over HTTP/1.1 gets `Connection: keep-alive` instead. One that asks (`close`, `keep-alive`) and
/// an HTTP/1.0 request keep what Pistache answers.
void keepConnectionAlive(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept;

} // namespace boxpp
