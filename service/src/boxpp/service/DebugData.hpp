#pragma once

#include <string>

namespace boxpp
{

/// The JSON object response `json` with its `debug_data` added: {"handler_fn_ms", "thread_id"} and,
/// when the thread handles a request (threadRequestUuid(), RequestUuid.hpp), "request_uuid". A
/// `debug_data` already there is replaced. Anything but a JSON object (a list response, not JSON)
/// is returned as it is.
std::string injectDebugData(const std::string& json, double handlerMilliseconds) noexcept;

} // namespace boxpp
