#include <cstdint>
#include <exception>
#include <memory>
#include <utility>

#include <boxpp/service/http/HttpServiceBase.hpp>
#include <spdlog/spdlog.h>

HttpServiceBase::HttpServiceBase() noexcept = default;

HttpServiceBase::~HttpServiceBase() noexcept = default;

bool HttpServiceBase::init(const Pistache::Address& address, const std::uint64_t threads) noexcept
{
  try // nothrow: Pistache
  {
    std::shared_ptr<Pistache::Http::Endpoint> endpoint = std::make_shared<Pistache::Http::Endpoint>(address);
    endpoint->init(Pistache::Http::Endpoint::options().threads(static_cast<int>(threads)).maxRequestSize(1024 * 1024));
    httpEndpoint_ = std::move(endpoint);
    return true;
  }
  catch (const std::exception& exception)
  {
    spdlog::error("[http] creating the endpoint failed: {}", exception.what());
    return false;
  }
}

Pistache::Rest::Router& HttpServiceBase::getRouter() noexcept
{
  return router_;
}

const Pistache::Rest::Router& HttpServiceBase::getRouter() const noexcept
{
  return router_;
}

bool HttpServiceBase::start() noexcept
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
  catch (const std::exception& exception)
  {
    spdlog::error("[http] serving failed: {}", exception.what());
    return false;
  }
}

void HttpServiceBase::shutdown() noexcept
{
  if (!httpEndpoint_)
  {
    return;
  }
  try // nothrow: Pistache
  {
    httpEndpoint_->shutdown();
  }
  catch (const std::exception& exception)
  {
    spdlog::error("[http] shutdown failed: {}", exception.what());
  }
}
