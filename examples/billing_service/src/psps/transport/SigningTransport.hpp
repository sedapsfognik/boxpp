#pragma once

#include <chrono>
#include <map>
#include <memory>
#include <string>

#include <boxpp/client/HttpTransport.hpp>

namespace billing
{

/// An HttpTransport that adds a provider's authentication to every call of a generated client:
/// it hands the final method, URL and body to getSignedHeaders() and sends the call through the shared
/// transport with those headers added (docs/DESIGN.md §4). A provider's transport derives from it
/// and implements getSignedHeaders(); the generated client never knows which provider it talks to.
class SigningTransport : public boxpp::HttpTransport
{
public:
  explicit SigningTransport(std::shared_ptr<boxpp::HttpTransport> shared) noexcept;
  ~SigningTransport() noexcept override = default;

  boxpp::HttpClientResponse
  get(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds timeoutMs) noexcept override;
  boxpp::HttpClientResponse
  remove(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds timeoutMs) noexcept override;
  boxpp::HttpClientResponse post(const std::string& url,
                                 const std::string& body,
                                 const std::string& contentType,
                                 const std::map<std::string, std::string>& headers,
                                 std::chrono::milliseconds timeoutMs) noexcept override;
  boxpp::HttpClientResponse put(const std::string& url,
                                const std::string& body,
                                const std::string& contentType,
                                const std::map<std::string, std::string>& headers,
                                std::chrono::milliseconds timeoutMs) noexcept override;
  boxpp::HttpClientResponse patch(const std::string& url,
                                  const std::string& body,
                                  const std::string& contentType,
                                  const std::map<std::string, std::string>& headers,
                                  std::chrono::milliseconds timeoutMs) noexcept override;

protected:
  /// The headers this provider adds to a call: its key, its signature of `body`, its content type.
  /// A header the client already set is replaced by the one returned here.
  virtual std::map<std::string, std::string> getSignedHeaders(const std::string& method, const std::string& url, const std::string& body) const noexcept = 0;

private:
  std::map<std::string, std::string>
  withSignature(const std::map<std::string, std::string>& headers, const std::string& method, const std::string& url, const std::string& body) const noexcept;

  std::shared_ptr<boxpp::HttpTransport> shared_;
};

} // namespace billing
