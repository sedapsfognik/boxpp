#pragma once

#include <string_view>

namespace boxpp
{

/// Runs a handler body for a handler macro (BOXPP_HTTP, BOXPP_WS, BOXPP_RMQ, BOXPP_TG_MESSAGE,
/// BOXPP_CHRON) and returns what it returns.
///
/// The handler boundary: the one place boxpp catches around code it didn't write
/// (.claude/rules/cpp-code.md, "No throw"). A handler returns its errors as values, but one
/// request's bug (an `.at()` that misses, a library call outside its storage boundary) must never
/// take the service down: an exception escaping `handler` is logged and becomes the transport's
/// error, built by `onError(message)` (a 500, a nacked message, an error reply, a failed job). The
/// message is logged, never sent. A body that doesn't throw pays nothing for this.
///
/// `transport` and `label` name the handler in the log line ("http", "/notes").
template<typename Handler, typename OnError>
auto guardHandler(std::string_view transport, std::string_view label, Handler&& handler, OnError&& onError) noexcept -> decltype(handler());

} // namespace boxpp

#include <boxpp/service/HandlerGuard.tpp>
