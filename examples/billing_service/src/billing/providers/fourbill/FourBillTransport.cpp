#include "billing/providers/fourbill/FourBillTransport.hpp"

#include "billing/providers/fourbill/FourBillWireNames.hpp"

#include <utility>

#include <spdlog/spdlog.h>

namespace billing::providers::fourbill
{

namespace
{

boxpp::HttpClientResponse noTransport() noexcept
{
  spdlog::error("[billing] 4bill's client has no transport");
  return boxpp::HttpClientResponse{
    .statusCode  = 0,
    .contentType = "",
    .body        = "",
    .headers     = {},
  };
}

// 4bill's answer as the response models read it.
boxpp::HttpClientResponse renamed(boxpp::HttpClientResponse response) noexcept
{
  return boxpp::HttpClientResponse{
    .statusCode  = response.statusCode,
    .contentType = std::move(response.contentType),
    .body        = answerFromWire(response.body),
    .headers     = std::move(response.headers),
  };
}

} // namespace

FourBillTransport::FourBillTransport(std::shared_ptr<boxpp::HttpTransport> shared) noexcept : shared_(std::move(shared))
{
}

boxpp::HttpClientResponse
FourBillTransport::get(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }
  return renamed(shared_->get(url, headers, timeoutMs));
}

boxpp::HttpClientResponse
FourBillTransport::remove(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }
  return renamed(shared_->remove(url, headers, timeoutMs));
}

boxpp::HttpClientResponse FourBillTransport::post(const std::string& url,
                                                  const std::string& body,
                                                  const std::string& contentType,
                                                  const std::map<std::string, std::string>& headers,
                                                  std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }
  return renamed(shared_->post(url, requestToWire(body), contentType, headers, timeoutMs));
}

boxpp::HttpClientResponse FourBillTransport::put(const std::string& url,
                                                 const std::string& body,
                                                 const std::string& contentType,
                                                 const std::map<std::string, std::string>& headers,
                                                 std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }
  return renamed(shared_->put(url, requestToWire(body), contentType, headers, timeoutMs));
}

boxpp::HttpClientResponse FourBillTransport::patch(const std::string& url,
                                                   const std::string& body,
                                                   const std::string& contentType,
                                                   const std::map<std::string, std::string>& headers,
                                                   std::chrono::milliseconds timeoutMs) noexcept
{
  if (!shared_)
  {
    return noTransport();
  }
  return renamed(shared_->patch(url, requestToWire(body), contentType, headers, timeoutMs));
}

} // namespace billing::providers::fourbill
