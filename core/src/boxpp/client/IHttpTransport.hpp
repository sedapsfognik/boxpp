#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace boxpp
{

// =============================================================================
// HTTP Transport Abstraction
// =============================================================================

/// Raw HTTP response returned by IHttpTransport.
struct HttpClientResponse
{
  std::int32_t statusCode = 0;
  std::string contentType;
  std::string body;
};

/// Minimal synchronous HTTP transport interface.
///
/// Implement this once per HTTP library and inject the concrete instance into
/// the generated client constructor.  A mock implementation is trivial to
/// write for unit tests.
class IHttpTransport
{
public:
  virtual ~IHttpTransport() = default;

  /// Perform a synchronous HTTP GET.
  /// @param timeoutMs  Request timeout (0 = no timeout).
  virtual HttpClientResponse get(const std::string& url,
                                 const std::map<std::string, std::string>& headers,
                                 std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept = 0;

  /// Perform a synchronous HTTP DELETE (`delete` is a C++ keyword).
  /// @param timeoutMs  Request timeout (0 = no timeout).
  virtual HttpClientResponse remove(const std::string& url,
                                    const std::map<std::string, std::string>& headers,
                                    std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept = 0;

  /// Perform a synchronous HTTP POST.
  /// @param timeoutMs  Request timeout (0 = no timeout).
  virtual HttpClientResponse post(const std::string& url,
                                  const std::string& body,
                                  const std::string& contentType,
                                  const std::map<std::string, std::string>& headers,
                                  std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept = 0;

  /// Perform a synchronous HTTP PUT.
  virtual HttpClientResponse put(const std::string& url,
                                 const std::string& body,
                                 const std::string& contentType,
                                 const std::map<std::string, std::string>& headers,
                                 std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept = 0;

  /// Perform a synchronous HTTP PATCH.
  virtual HttpClientResponse patch(const std::string& url,
                                   const std::string& body,
                                   const std::string& contentType,
                                   const std::map<std::string, std::string>& headers,
                                   std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept = 0;
};

// =============================================================================
// Result Types
// =============================================================================

/// Result for endpoints that return a typed response model.
template<typename T>
struct ClientResult
{
  std::shared_ptr<const T> data;    ///< Deserialised response (null on error)
  std::optional<std::string> error; ///< Error message (nullopt on success)
  std::int32_t statusCode = 0;      ///< Raw HTTP status code

  bool ok() const noexcept
  {
    return !error.has_value() && data != nullptr;
  }
};

/// Result for endpoints that return no response body (void).
struct ClientVoidResult
{
  std::optional<std::string> error;
  std::int32_t statusCode = 0;

  bool ok() const noexcept
  {
    return !error.has_value();
  }
};

} // namespace boxpp
