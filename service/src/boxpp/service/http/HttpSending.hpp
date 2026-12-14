#pragma once

#include <string>

#include <pistache/http.h>

namespace boxpp
{

/// Sends a response: `mime` empty sends the status alone. Every response goes out here, the one
/// place that catches Pistache: it throws when it can't send (a closed connection, a response
/// already sent), which is logged, never thrown on.
void sendHttp(Pistache::Http::ResponseWriter& res, Pistache::Http::Code code, const std::string& body, const std::string& mime) noexcept;

/// Sends one of boxpp's own errors as a JSON Error (HttpErrorJson.hpp).
void sendHttpError(Pistache::Http::ResponseWriter& res, Pistache::Http::Code code, const std::string& message) noexcept;

} // namespace boxpp
