#pragma once

#include <map>
#include <optional>
#include <string>

#include <pistache/http_defs.h>

#include <string_view>

namespace Pistache::Rest // NOLINT(readability-identifier-naming): Pistache's own names
{
class Request;
} // namespace Pistache::Rest

namespace boxpp
{

/// One HTTP request as the runtime reads it. Everything taken from Pistache's
/// request (the header map, a header, the request UUID, the client's address, the
/// query string, the form fields) is read or parsed once, on first use, and kept
/// for the rest of the request: authorization, validation, logging and the
/// handler all ask this object. The route lambda makes one per request; it
/// lives no longer than Pistache's request it refers to.
class HttpRequest
{
public:
  explicit HttpRequest(const Pistache::Rest::Request& request) noexcept;

  HttpRequest(const HttpRequest&)            = delete;
  HttpRequest& operator=(const HttpRequest&) = delete;

  Pistache::Http::Method method() const noexcept;

  /// The HTTP version of the request line (1.0 or 1.1).
  Pistache::Http::Version version() const noexcept;

  /// The method's name, for logs ("GET", "POST", …).
  const char* methodName() const noexcept;

  /// The path, as Pistache received it.
  const std::string& path() const noexcept;

  /// The query string, without the '?'.
  const std::string& queryString() const noexcept;

  /// The body, as Pistache received it.
  const std::string& body() const noexcept;

  /// The headers by lower-cased name (header names are case-insensitive).
  const std::map<std::string, std::string>& headers() const noexcept;

  /// One header's value; `lowerCaseName` as headers() keys it.
  std::optional<std::string_view> header(std::string_view lowerCaseName) const noexcept;

  /// X-Request-Id, or a new UUID v4 when the request has none.
  const std::string& requestUuid() const noexcept;

  /// The first address of X-Forwarded-For, or the peer's.
  const std::string& clientIp() const noexcept;

  /// The body's `key=value&…` fields.
  const std::map<std::string, std::string>& formData() const noexcept;

private:
  const Pistache::Rest::Request& request_;

  // Filled on first use. A request is handled on one thread.
  mutable std::optional<std::string> queryString_;
  mutable std::optional<std::map<std::string, std::string>> headers_;
  mutable std::optional<std::string> requestUuid_;
  mutable std::optional<std::string> clientIp_;
  mutable std::optional<std::map<std::string, std::string>> formData_;
};

} // namespace boxpp
