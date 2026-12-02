#pragma once

#include <cstddef>
#include <memory>

#include <pistache/endpoint.h>
#include <pistache/router.h>

// Generic Pistache-based HTTP server, owned (optionally) by BaseService.
//
// Unlike before, this is NOT a base class of a service. Endpoint creation is
// deferred to init(addr, threads) so a service can be constructed without any
// HTTP configuration and only build/serve the endpoint when 'http' settings are
// present. A service registers its routes onto getRouter() (in its own
// setupHttpRoutes()), then start() serves in the background until shutdown().
class HttpServiceBase
{
public:
  HttpServiceBase()          = default;
  virtual ~HttpServiceBase() = default;

  // Create the Pistache endpoint bound to addr and configure worker threads.
  // Must be called before start(). Routes are registered separately by the
  // owning service via getRouter().
  void init(const Pistache::Address& addr, std::size_t threads = 1)
  {
    httpEndpoint_ = std::make_shared<Pistache::Http::Endpoint>(addr);
    auto opts     = Pistache::Http::Endpoint::options().threads(static_cast<int>(threads)).maxRequestSize(1024 * 1024);
    httpEndpoint_->init(opts);
  }

  // Router that the owning service binds its routes to.
  Pistache::Rest::Router& getRouter()
  {
    return router_;
  }
  const Pistache::Rest::Router& getRouter() const
  {
    return router_;
  }

  // Install the router handler and start serving on background worker threads.
  // Non-blocking: returns immediately and keeps serving until shutdown().
  void start()
  {
    httpEndpoint_->setHandler(router_.handler());
    httpEndpoint_->serveThreaded();
  }

  void shutdown()
  {
    if (httpEndpoint_)
    {
      httpEndpoint_->shutdown();
    }
  }

private:
  std::shared_ptr<Pistache::Http::Endpoint> httpEndpoint_;
  Pistache::Rest::Router                    router_;
};
