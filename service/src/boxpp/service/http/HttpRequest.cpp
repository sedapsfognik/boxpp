#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <optional>
#include <sstream>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/RequestUuid.hpp>
#include <boxpp/service/http/HttpLogging.hpp>
#include <boxpp/service/http/HttpRequest.hpp>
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

Pistache::Http::Version HttpRequest::version() const noexcept
{
  return request_.version();
}

const char* HttpRequest::methodName() const noexcept
{
  return httpMethodName(request_.method());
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
                     [](const unsigned char character)
                     {
                       return static_cast<char>(std::tolower(character));
                     });

      byName.insert_or_assign(std::move(lower), header.value());
    }

    headers_ = std::move(byName);
  }

  return *headers_;
}

std::optional<std::string_view> HttpRequest::header(const std::string_view lowerCaseName) const noexcept
{
  const std::map<std::string, std::string>& all = headers();
  const auto value                              = all.find(std::string(lowerCaseName));
  return value != all.end() ? std::optional<std::string_view>(value->second) : std::nullopt;
}

const std::string& HttpRequest::requestUuid() const noexcept
{
  if (!requestUuid_)
  {
    const std::optional<std::string_view> given = header("x-request-id");
    requestUuid_                                = given && !given->empty() ? std::string(*given) : generateRequestUuid();
  }

  return *requestUuid_;
}

const std::string& HttpRequest::clientIp() const noexcept
{
  if (!clientIp_)
  {
    const std::optional<std::string_view> forwarded = header("x-forwarded-for");
    // X-Forwarded-For may be a comma-separated list; take the first entry
    clientIp_ = forwarded && !forwarded->empty() ? std::string(slice(*forwarded, 0, forwarded->find(','))) : request_.address().host();
  }

  return *clientIp_;
}

const std::map<std::string, std::string>& HttpRequest::formData() const noexcept
{
  if (!formData_)
  {
    std::map<std::string, std::string> fields;
    // `key=value` pairs separated by '&'; a pair without '=' is skipped.
    std::istringstream stream(request_.body());
    std::string pair;
    while (std::getline(stream, pair, '&'))
    {
      const std::uint64_t equals = pair.find('=');
      if (equals != std::string::npos)
      {
        fields.insert_or_assign(std::string(slice(pair, 0, equals)), std::string(slice(pair, equals + 1)));
      }
    }

    formData_ = std::move(fields);
  }

  return *formData_;
}

} // namespace boxpp
