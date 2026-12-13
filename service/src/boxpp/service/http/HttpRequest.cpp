#include <algorithm>
#include <cctype>
#include <sstream>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/http/HttpRequest.hpp>
#include <boxpp/service/http/HttpRoutes.hpp>
#include <pistache/router.h>

namespace boxpp
{

HttpRequest::HttpRequest(const Pistache::Rest::Request& request) noexcept : request_(request)
{
}

Pistache::Http::Method HttpRequest::method() const noexcept
{
  return request_.method();
}

const char* HttpRequest::methodName() const noexcept
{
  return boxpp::httpMethodName(request_.method());
}

const std::string& HttpRequest::path() const noexcept
{
  return request_.resource();
}

const std::string& HttpRequest::queryString() const noexcept
{
  if (!queryString_)
  {
    queryString_ = request_.query().as_str();
  }
  return *queryString_;
}

const std::string& HttpRequest::body() const noexcept
{
  return request_.body();
}

const std::map<std::string, std::string>& HttpRequest::headers() const noexcept
{
  if (!headers_)
  {
    std::map<std::string, std::string> byName;
    for (const auto& [name, header] : request_.headers().rawList())
    {
      std::string lower = name;
      std::transform(lower.begin(),
                     lower.end(),
                     lower.begin(),
                     [](const unsigned char c)
                     {
                       return static_cast<char>(std::tolower(c));
                     });
      byName.insert_or_assign(std::move(lower), header.value());
    }
    headers_ = std::move(byName);
  }
  return *headers_;
}

std::optional<std::string_view> HttpRequest::header(const std::string_view lowerCaseName) const noexcept
{
  const auto& all = headers();
  const auto it   = all.find(std::string(lowerCaseName));
  return it != all.end() ? std::optional<std::string_view>(it->second) : std::nullopt;
}

const std::string& HttpRequest::requestUuid() const noexcept
{
  if (!requestUuid_)
  {
    const auto given = header("x-request-id");
    requestUuid_     = given && !given->empty() ? std::string(*given) : boxpp::generateRequestUuid();
  }
  return *requestUuid_;
}

const std::string& HttpRequest::clientIp() const noexcept
{
  if (!clientIp_)
  {
    const auto forwarded = header("x-forwarded-for");
    // X-Forwarded-For may be a comma-separated list; take the first entry
    clientIp_ = forwarded && !forwarded->empty() ? std::string(forwarded->substr(0, forwarded->find(','))) : request_.address().host();
  }
  return *clientIp_;
}

const std::map<std::string, std::string>& HttpRequest::formData() const noexcept
{
  if (!formData_)
  {
    std::map<std::string, std::string> fields;
    // Simple form parsing - split by & and =
    std::istringstream stream(request_.body());
    std::string pair;
    while (std::getline(stream, pair, '&'))
    {
      const auto eqPos = pair.find('=');
      if (eqPos != std::string::npos)
      {
        fields.insert_or_assign(std::string(slice(pair, 0, eqPos)), std::string(slice(pair, eqPos + 1)));
      }
    }
    formData_ = std::move(fields);
  }
  return *formData_;
}

} // namespace boxpp
