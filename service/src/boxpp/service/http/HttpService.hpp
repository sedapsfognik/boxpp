#pragma once

#include <cstdint>
#include <memory>

#include <pistache/endpoint.h>
#include <pistache/router.h>
#include <spdlog/spdlog.h>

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
  // owning service via getRouter(). False (logged) when Pistache refuses.
  bool init(const Pistache::Address& addr, std::uint64_t threads = 1) noexcept
  {
    try // nothrow: Pistache
    {
      auto endpoint   = std::make_shared<Pistache::Http::Endpoint>(addr);
      const auto opts = Pistache::Http::Endpoint::options().threads(static_cast<int>(threads)).maxRequestSize(1024 * 1024);
      endpoint->init(opts);
      httpEndpoint_ = std::move(endpoint);
      return true;
    }
    catch (const std::exception& e)
    {
      spdlog::error("[http] creating the endpoint failed: {}", e.what());
      return false;
    }
  }

  // Router that the owning service binds its routes to.
  Pistache::Rest::Router& getRouter() noexcept
  {
    return router_;
  }

  const Pistache::Rest::Router& getRouter() const noexcept
  {
    return router_;
  }

  // Install the router handler and start serving on background worker threads.
  // Non-blocking: returns immediately and keeps serving until shutdown(). False
  // (logged) before a successful init(), or when Pistache can't serve (the port is taken).
  bool start() noexcept
  {
    if (!httpEndpoint_)
    {
      return false;
    }
    try // nothrow: Pistache
    {
      httpEndpoint_->setHandler(router_.handler());
      httpEndpoint_->serveThreaded();
      return true;
    }
    catch (const std::exception& e)
    {
      spdlog::error("[http] serving failed: {}", e.what());
      return false;
    }
  }

  void shutdown() noexcept
  {
    if (!httpEndpoint_)
    {
      return;
    }
    try // nothrow: Pistache
    {
      httpEndpoint_->shutdown();
    }
    catch (const std::exception& e)
    {
      spdlog::error("[http] shutdown failed: {}", e.what());
    }
  }

private:
  std::shared_ptr<Pistache::Http::Endpoint> httpEndpoint_;
  Pistache::Rest::Router router_;
};
