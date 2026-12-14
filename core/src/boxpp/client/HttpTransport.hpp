#pragma once

#include <chrono>
#include <map>
#include <string>

#include <boxpp/client/HttpClientResponse.hpp>

namespace boxpp
{

/// Minimal synchronous HTTP transport interface.
///
/// Implement this once per HTTP library and inject the concrete instance into
/// the generated client constructor.  A mock implementation is trivial to
/// write for unit tests.
class HttpTransport
{
public:
  virtual ~HttpTransport() noexcept = default;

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

} // namespace boxpp
