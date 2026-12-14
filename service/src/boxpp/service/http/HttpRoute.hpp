#pragma once

#include <functional>
#include <string>

#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http.h>

namespace boxpp
{

class BaseService;

/// One HTTP endpoint of a service (`http/<server>/<method>/<path>` in its spec), as BOXPP_HTTP
/// registers it (HttpRouteMacros.hpp) and bindHttpRoutes (HttpRouteBinding.hpp) serves it.
struct HttpRoute
{
  std::string server; ///< the resources.http name; "" for the service's only server
  Pistache::Http::Method method;
  std::string path; ///< as the router matches it ("/notes/:public_id")
  /// Authorizes, validates, runs the handler and sends its response (HttpRouteMacros.hpp).
  std::function<void(BaseService& service, const HttpRequest& req, Pistache::Http::ResponseWriter res)> handler;
};

} // namespace boxpp
