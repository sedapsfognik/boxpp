#pragma once

#include <map>
#include <string>

#include <boxpp/client/http_transport.hpp>
#include <curl/curl.h>

namespace boxpp
{

/// libcurl-based implementation of IHttpTransport.
///
/// Create a single instance and share it across all clients.
/// Thread-safety: each call creates its own CURL handle — safe to call
/// concurrently from different threads.
///
/// Remember to call curl_global_init(CURL_GLOBAL_ALL) once at program start
/// (before the first request) and curl_global_cleanup() at exit.
class CurlTransport : public IHttpTransport
{
public:
  HttpClientResponse get(const std::string& url,
                         const std::map<std::string, std::string>& headers,
                         std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept override;

  HttpClientResponse remove(const std::string& url,
                            const std::map<std::string, std::string>& headers,
                            std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept override;

  HttpClientResponse post(const std::string& url,
                          const std::string& body,
                          const std::string& contentType,
                          const std::map<std::string, std::string>& headers,
                          std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept override;

  HttpClientResponse put(const std::string& url,
                         const std::string& body,
                         const std::string& contentType,
                         const std::map<std::string, std::string>& headers,
                         std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept override;

  HttpClientResponse patch(const std::string& url,
                           const std::string& body,
                           const std::string& contentType,
                           const std::map<std::string, std::string>& headers,
                           std::chrono::milliseconds timeoutMs = std::chrono::milliseconds{10000}) noexcept override;

private:
  static std::size_t writeCallback(char* ptr, std::size_t size, std::size_t nmemb, std::string* buf) noexcept;

  static HttpClientResponse perform(const std::string& url,
                                    const std::string& method,
                                    const std::string& body,
                                    const std::string& contentType,
                                    const std::map<std::string, std::string>& headers,
                                    std::chrono::milliseconds timeoutMs) noexcept;
};

} // namespace boxpp
