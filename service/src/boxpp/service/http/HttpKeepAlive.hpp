#pragma once

#include <cstdint>
#include <optional>

#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http.h>

namespace boxpp
{

/// Keeps the client's connection open for its next request, as HTTP/1.1 does by default.
/// Pistache (0.4.25) answers `Connection: Close` to every request without a Connection header, so
/// every client opened a new TCP connection per call: a request that sends no Connection header
/// over HTTP/1.1 gets `Connection: keep-alive` instead. One that asks (`close`, `keep-alive`) and
/// an HTTP/1.0 request keep what Pistache answers.
///
/// With `requestsPerConnection` (the server's `keep_alive_requests`), every that-many-th answer of a
/// worker thread says `Connection: close` instead, so each connection is closed after about that
/// many requests and its client reconnects to whichever instance the load balancer picks.
void keepConnectionAlive(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::optional<std::uint32_t>& requestsPerConnection) noexcept;

} // namespace boxpp
