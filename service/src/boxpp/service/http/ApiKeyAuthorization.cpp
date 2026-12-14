#include <optional>
#include <string>

#include <boxpp/service/http/ApiKeyAuthorization.hpp>
#include <boxpp/service/http/HttpLogging.hpp>
#include <boxpp/service/http/HttpSending.hpp>
#include <spdlog/spdlog.h>

#include <string_view>

namespace boxpp
{

bool authorizeApiKey(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::string& apiKey) noexcept
{
  const std::optional<std::string_view> apiKeyHeader = req.header("x-api-key");
  const std::optional<std::string_view> given        = apiKeyHeader ? apiKeyHeader : req.header("x-auth-token");
  if (!given)
  {
    if (httpLog401Enabled())
    {
      spdlog::warn("[http] 401 missing auth key: {} {}", req.methodName(), req.path());
    }
    sendHttpError(res, Pistache::Http::Code::Unauthorized, "X-API-Key or X-Auth-Token header required");
    return false;
  }
  if (*given != apiKey)
  {
    if (httpLog401Enabled())
    {
      spdlog::warn("[http] 401 invalid API key: {} {}", req.methodName(), req.path());
    }
    sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid API key");
    return false;
  }
  return true;
}

} // namespace boxpp
