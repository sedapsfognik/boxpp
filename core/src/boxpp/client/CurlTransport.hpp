#pragma once

#include <chrono>
#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <boxpp/client/HttpTransport.hpp>
#include <curl/curl.h>

#include <string_view>

namespace boxpp
{

/// libcurl-based implementation of HttpTransport.
///
/// Create a single instance and share it across all clients.
/// Connections are kept alive: the transport keeps the curl handles of finished calls and the
/// next call takes one, so it reuses that handle's open connection to the same host instead of
/// opening a new one (and its DNS cache). It holds as many handles as calls ever ran at once.
/// Thread-safety: a call takes a handle no other call uses — safe to call concurrently from
/// different threads.
///
/// Remember to call curl_global_init(CURL_GLOBAL_ALL) once at program start
/// (before the first request) and curl_global_cleanup() at exit, after the last transport is gone.
class CurlTransport : public HttpTransport
{
public:
  CurlTransport() noexcept                       = default;
  CurlTransport(const CurlTransport&)            = delete;
  CurlTransport& operator=(const CurlTransport&) = delete;
  ~CurlTransport() noexcept override             = default;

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
  /// A curl easy handle the transport owns; it keeps its connections open between calls.
  using CurlHandle = std::unique_ptr<CURL, void (*)(CURL*)>;

  /// libcurl's callbacks, in its C signature: `userdata` is what CURLOPT_WRITEDATA / CURLOPT_HEADERDATA
  /// point at (the response's body, its header map). Each checks it and passes a reference on.
  static std::size_t writeCallback(char* data, std::size_t size, std::size_t count, void* userdata) noexcept;
  static std::size_t headerCallback(char* data, std::size_t size, std::size_t count, void* userdata) noexcept;
  /// One header line of the response into `headers` (name lower-cased, value trimmed).
  static void addHeaderLine(std::string_view line, std::map<std::string, std::string>& headers) noexcept;

  HttpClientResponse perform(const std::string& url,
                             const std::string& method,
                             const std::string& body,
                             const std::string& contentType,
                             const std::map<std::string, std::string>& headers,
                             std::chrono::milliseconds timeoutMs) noexcept;
  /// An idle handle, or a new one when every handle is in a call (null when curl can't make one).
  CurlHandle takeHandle() noexcept;
  /// Back to the idle handles, its options cleared and its connections kept.
  void giveBack(CurlHandle handle) noexcept;

  std::mutex mutex_;
  std::vector<CurlHandle> idle_;
};

} // namespace boxpp
