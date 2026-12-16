#include "billing/transport/SigningTransport.hpp"

#include <utility>

#include <spdlog/spdlog.h>

namespace billing
{

namespace
{

boxpp::HttpClientResponse noTransport() noexcept
{
  spdlog::error("[billing] a provider client has no transport");
  return boxpp::HttpClientResponse{
    .statusCode  = 0,
    .contentType = "",
    .body        = "",
    .headers     = {},
  };
}

} // namespace

SigningTransport::SigningTransport(std::shared_ptr<boxpp::HttpTransport> shared) noexcept : shared_(std::move(shared))
{
}

boxpp::HttpClientResponse
SigningTransport::get(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }

  return shared_->get(url, withSignature(headers, "GET", url, ""), timeoutMs);
}

boxpp::HttpClientResponse
SigningTransport::remove(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }

  return shared_->remove(url, withSignature(headers, "DELETE", url, ""), timeoutMs);
}

boxpp::HttpClientResponse SigningTransport::post(const std::string& url,
                                                 const std::string& body,
                                                 const std::string& contentType,
                                                 const std::map<std::string, std::string>& headers,
                                                 std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }

  return shared_->post(url, body, contentType, withSignature(headers, "POST", url, body), timeoutMs);
}

boxpp::HttpClientResponse SigningTransport::put(const std::string& url,
                                                const std::string& body,
                                                const std::string& contentType,
                                                const std::map<std::string, std::string>& headers,
                                                std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }

  return shared_->put(url, body, contentType, withSignature(headers, "PUT", url, body), timeoutMs);
}

boxpp::HttpClientResponse SigningTransport::patch(const std::string& url,
                                                  const std::string& body,
                                                  const std::string& contentType,
                                                  const std::map<std::string, std::string>& headers,
                                                  std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }

  return shared_->patch(url, body, contentType, withSignature(headers, "PATCH", url, body), timeoutMs);
}

std::map<std::string, std::string> SigningTransport::withSignature(const std::map<std::string, std::string>& headers,
                                                                   const std::string& method,
                                                                   const std::string& url,
                                                                   const std::string& body) const noexcept
{
  std::map<std::string, std::string> signedCall = headers;
  for (const auto& [name, value] : signedHeaders(method, url, body))
  {
    signedCall.insert_or_assign(name, value);
  }

  return signedCall;
}

} // namespace billing
