#pragma once

#include <exception>
#include <string>

#include <spdlog/spdlog.h>

#include <string_view>

namespace boxpp
{

/// Runs a handler body for a transport macro (BOXPP_RMQ, BOXPP_WS, BOXPP_TG_MESSAGE, BOXPP_CHRON;
/// BOXPP_HTTP has the same in BOXPP_INVOKE_TYPED_HANDLER). Handler bodies hold business logic
/// only and never need a try/catch: an exception escaping one is logged and becomes the
/// transport's error result — `onError(message)` builds it (a nacked message, an error reply, a
/// failed job). Code that doesn't throw pays nothing for this.
template<typename Fn, typename OnError>
auto guardHandler(std::string_view transport, std::string_view label, Fn&& fn, OnError&& onError) -> decltype(fn())
{
  try
  {
    return fn();
  }
  catch (const std::exception& e)
  {
    spdlog::error("[{}] {}: uncaught exception: {}", transport, label, e.what());
    return onError(std::string(e.what()));
  }
  catch (...)
  {
    spdlog::error("[{}] {}: uncaught unknown exception", transport, label);
    return onError(std::string("unknown exception"));
  }
}

} // namespace boxpp
