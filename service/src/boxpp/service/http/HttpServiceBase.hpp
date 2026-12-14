#pragma once

#include <cstdint>
#include <memory>

#include <pistache/endpoint.h>
#include <pistache/router.h>

/// One HTTP server (a `resources.http` name), on Pistache, owned by BaseService.
///
/// Its endpoint is created by init(address, threads). The service binds its routes to getRouter()
/// (the generated setupHttpRoutes()), then start() serves in the background until shutdown().
class HttpServiceBase
{
public:
  HttpServiceBase() noexcept          = default;
  virtual ~HttpServiceBase() noexcept = default;

  /// Creates the Pistache endpoint bound to `address`, with `threads` worker threads. Must be
  /// called before start(). False (logged) when Pistache refuses.
  bool init(const Pistache::Address& address, std::uint64_t threads = 1) noexcept;

  /// The router the service binds its routes to.
  Pistache::Rest::Router& getRouter() noexcept;

  const Pistache::Rest::Router& getRouter() const noexcept;

  /// Installs the router and serves on background worker threads. Non-blocking: returns at once
  /// and serves until shutdown(). False (logged) before a successful init(), or when Pistache can't
  /// serve (the port is taken).
  bool start() noexcept;

  void shutdown() noexcept;

private:
  std::shared_ptr<Pistache::Http::Endpoint> httpEndpoint_;
  Pistache::Rest::Router router_;
};
