#pragma once

#include <exception>
#include <string>

#include <boxpp/service/HandlerGuard.hpp>
#include <spdlog/spdlog.h>

#include <string_view>

namespace boxpp
{

template<typename Handler, typename OnError>
auto guardHandler(const std::string_view transport, const std::string_view label, Handler&& handler, OnError&& onError) noexcept -> decltype(handler())
{
  try // nothrow: the handler boundary (code boxpp didn't write)
  {
    return handler();
  }
  catch (const std::exception& exception)
  {
    spdlog::error("[{}] {}: uncaught exception: {}", transport, label, exception.what());
    return onError(std::string(exception.what()));
  }
  catch (...)
  {
    spdlog::error("[{}] {}: uncaught unknown exception", transport, label);
    return onError(std::string("unknown exception"));
  }
}

} // namespace boxpp
