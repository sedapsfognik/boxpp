#pragma once

// HTTP logging, by category, each gated by a flag of the HTTP server's settings (HttpSettings):
//   log_request  — inbound request (method, path, body)                   @ info
//   log_200      — successful (2xx) responses                             @ info
//   log_400      — Bad Request (validation failures)                      @ warn
//   log_401      — Unauthorized (auth failures)                           @ warn
//   log_404      — Not Found (no matching route)                          @ warn
//   log_500      — Internal Server Error (a handler that threw)           @ error
// Bodies are previewed by boxpp::bodyPreview (LogPreview.hpp): text in any language stays
// readable, control bytes and invalid UTF-8 are escaped as \xHH, capped at 8 KB. Headers are never
// logged, so no auth token leaks.

#include <cstdint>
#include <string>

#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http_defs.h>
#include <settings/HttpSettings.hpp>

#include <string_view>

namespace boxpp
{

/// The settings of the HTTP server handling the current request. A service may run several HTTP
/// servers (resources.http), each with its own logging flags; the route bound to a server sets
/// this before the request is handled, on that server's worker thread.
HttpSettings::CPtr& threadHttpSettings() noexcept;

// The logging flags of the server handling the current request; false when there is none.
bool httpLogRequestEnabled() noexcept;
bool httpLog200Enabled() noexcept;
bool httpLog400Enabled() noexcept;
bool httpLog401Enabled() noexcept;
bool httpLog404Enabled() noexcept;
bool httpLog500Enabled() noexcept;

/// The flag of the category an HTTP status belongs to (401 and 403 are log_401).
bool httpLogEnabledFor(std::int32_t httpCode) noexcept;

/// Logs an inbound request (its client address, request UUID and body) when `enabled`.
void logHttpRequest(bool enabled, std::string_view method, std::string_view path, const HttpRequest& req) noexcept;

/// Logs a response at the level of its status (info, warn for 4xx, error for 5xx) when `enabled`.
void logHttpResponse(bool enabled, std::int32_t httpCode, const std::string& body) noexcept;

/// The method's name for the logs ("GET", "POST", …; "HTTP" for any other).
const char* httpMethodName(Pistache::Http::Method method) noexcept;

} // namespace boxpp
