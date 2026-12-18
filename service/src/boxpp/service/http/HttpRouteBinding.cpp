#include <string>
#include <utility>
#include <vector>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/RequestUuid.hpp>
#include <boxpp/service/http/HttpErrorJson.hpp>
#include <boxpp/service/http/HttpKeepAlive.hpp>
#include <boxpp/service/http/HttpLogging.hpp>
#include <boxpp/service/http/HttpRequest.hpp>
#include <boxpp/service/http/HttpRouteBinding.hpp>
#include <boxpp/service/http/HttpSending.hpp>
#include <boxpp/service/http/HttpServiceBase.hpp>
#include <pistache/router.h>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

/// Runs one request of `route` on the server whose settings are `settings`.
void serveRoute(
  BaseService& service, const HttpRoute& route, const HttpSettings::CPtr& settings, const HttpRequest& req, Pistache::Http::ResponseWriter res) noexcept
{
  threadHttpSettings() = settings;
  threadRequestUuid()  = req.requestUuid();
  logHttpRequest(httpLogRequestEnabled(), httpMethodName(route.method), route.path, req);
  guardHandler(
    "http",
    req.path(),
    [&service, &route, &req, &res]()
    {
      route.handler(service, req, std::move(res));
    },
    [](const std::string& /*what*/) noexcept
    {
      // The route owns its response: none was sent.
    });
}

/// Answers a request that matches no route: a 404 JSON Error, logged when the server's log_404 is
/// set (at warning level, so failed routing stands out).
void serveNotFound(const HttpSettings::CPtr& settings, const HttpRequest& req, Pistache::Http::ResponseWriter res) noexcept
{
  threadHttpSettings() = settings;
  threadRequestUuid()  = req.requestUuid(); // the 404 logs this request's, not the last one's
  if (httpLog404Enabled())
  {
    spdlog::warn("[http] no matching route: {} {} -> 404", req.methodName(), req.path());
  }

  logHttpRequest(httpLogRequestEnabled(), req.methodName(), req.path(), req);
  const std::string body = httpErrorJson("Not Found");
  logHttpResponse(httpLog404Enabled(), 404, body);
  sendHttp(res, Pistache::Http::Code::Not_Found, body, "application/json");
}

} // namespace

void bindHttpRoutes(BaseService& service, const std::vector<HttpRoute>& routes, const std::string& server) noexcept
{
  const HttpSettings::CPtr httpSettings = service.getHttpSettings(server);
  const bool onlyServer                 = service.httpServerNames().size() == 1;
  Pistache::Rest::Router& router        = service.getHttpServer(server).getRouter();
  for (const HttpRoute& route : routes)
  {
    if (route.server.empty() && !onlyServer)
    {
      spdlog::warn("[http] {} {} names no server and the service has several; not bound to '{}'", httpMethodName(route.method), route.path, server);
      continue;
    }

    if (!route.server.empty() && route.server != server)
    {
      continue;
    }

    router.addRoute(route.method,
                    route.path,
                    [&service, route, httpSettings](const Pistache::Rest::Request& pistacheRequest, Pistache::Http::ResponseWriter res)
                    {
                      const HttpRequest req(pistacheRequest); // read once, reused by the whole request
                      keepConnectionAlive(req, res, httpSettings->keepAliveRequests());
                      serveRoute(service, route, httpSettings, req, std::move(res));
                      return Pistache::Rest::Route::Result::Ok;
                    });
  }

  router.addNotFoundHandler(
    [httpSettings](const Pistache::Rest::Request& pistacheRequest, Pistache::Http::ResponseWriter res)
    {
      const HttpRequest req(pistacheRequest);
      keepConnectionAlive(req, res, httpSettings->keepAliveRequests());
      serveNotFound(httpSettings, req, std::move(res));
      return Pistache::Rest::Route::Result::Ok;
    });
}

} // namespace boxpp
