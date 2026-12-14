#pragma once

#include <string>

namespace boxpp
{

/// A random UUID v4 (xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx).
std::string generateRequestUuid() noexcept;

/// The UUID of the request this thread handles. Every HTTP route and WebSocket message sets it
/// before the handler runs; injectDebugData (DebugData.hpp) puts it in the response.
std::string& threadRequestUuid() noexcept;

} // namespace boxpp
