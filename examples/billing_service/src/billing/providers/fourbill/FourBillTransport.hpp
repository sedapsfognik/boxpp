#pragma once

#include <chrono>
#include <map>
#include <memory>
#include <string>

#include <boxpp/client/HttpTransport.hpp>

namespace billing::providers::fourbill
{

/// The transport of 4bill's generated client: the shared one, with the payer's key renamed on the way
/// (FourBillWireNames: `payer` in our models, `fields` on 4bill's wire). 4bill authenticates by the `auth`
/// object in the body, which billing computes into the request model, so this adds no header.
/// TODO(billing): today TLS verification is off for 4bill (bug 10, FourBillPp.cpp:86,193,237); the shared
/// transport verifies.
class FourBillTransport : public boxpp::HttpTransport
{
public:
  explicit FourBillTransport(std::shared_ptr<boxpp::HttpTransport> shared) noexcept;
  ~FourBillTransport() noexcept override = default;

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

private:
  std::shared_ptr<boxpp::HttpTransport> shared_;
};

} // namespace billing::providers::fourbill
