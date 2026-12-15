#pragma once

#include "billing/transport/SigningTransport.hpp"

#include <map>
#include <memory>
#include <string>

namespace billing
{

/// A SigningTransport that adds the same headers to every call: a provider's static API key, a bearer
/// token, account_service's X-Auth-Token.
class HeaderTransport : public SigningTransport
{
public:
  HeaderTransport(std::shared_ptr<boxpp::HttpTransport> shared, std::map<std::string, std::string> headers) noexcept;

protected:
  std::map<std::string, std::string> signedHeaders(const std::string& method, const std::string& url, const std::string& body) const noexcept override;

private:
  std::map<std::string, std::string> headers_;
};

} // namespace billing
