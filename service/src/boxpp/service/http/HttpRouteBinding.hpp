#pragma once

#include <string>
#include <vector>

#include <boxpp/service/http/HttpRoute.hpp>

namespace boxpp
{

class BaseService;

/// Binds the routes of one HTTP server (a resources.http name) to its router, and a not-found
/// handler (a 404 JSON Error, logged when the server's log_404 is set); the generated
/// setupHttpRoutes() calls it once per server the service declares. A route that names no server
/// is bound only when the service has one server.
///
/// Every request is read once into a boxpp::HttpRequest, gets its request UUID (X-Request-Id or a
/// new one) and the server's settings for logging, is logged when the server's log_request is set,
/// and runs its route inside guardHandler.
void bindHttpRoutes(BaseService& service, const std::vector<HttpRoute>& routes, const std::string& server) noexcept;

} // namespace boxpp
