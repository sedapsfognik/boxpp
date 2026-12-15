#include "billing/transport/HeaderTransport.hpp"

#include <utility>

namespace billing
{

HeaderTransport::HeaderTransport(std::shared_ptr<boxpp::HttpTransport> shared, std::map<std::string, std::string> headers) noexcept
  : SigningTransport(std::move(shared))
  , headers_(std::move(headers))
{
}

std::map<std::string, std::string>
HeaderTransport::signedHeaders(const std::string& /*method*/, const std::string& /*url*/, const std::string& /*body*/) const noexcept
{
  return headers_;
}

} // namespace billing
