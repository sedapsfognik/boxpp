#pragma once

#include <exception>
#include <string>

#include <spdlog/spdlog.h>

#include <string_view>

namespace boxpp
{

/// Runs a handler body for a transport macro (BOXPP_RMQ, BOXPP_WS, BOXPP_TG_MESSAGE, BOXPP_CHRON;
/// BOXPP_HTTP has the same in BOXPP_INVOKE_TYPED_HANDLER and its raw route).
///
/// The handler boundary: the one place boxpp catches around code it didn't write
/// (.claude/rules/cpp-code.md, "No throw"). A handler returns its errors as values, but one
/// request's bug (an `.at()` that misses, a library call outside its storage boundary) must never
/// take the service down: an exception escaping the body is logged and becomes the transport's
/// error, built by `onError(message)` (a 500, a nacked message, an error reply, a failed job). The
/// message is logged, never sent. A body that doesn't throw pays nothing for this.
template<typename Fn, typename OnError>
auto guardHandler(std::string_view transport, std::string_view label, Fn&& fn, OnError&& onError) noexcept -> decltype(fn())
{
  try // nothrow: the handler boundary (code boxpp didn't write)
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
