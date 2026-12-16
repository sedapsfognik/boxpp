#include <string>

#include <boxpp/service/http/HttpLogging.hpp>
#include <boxpp/service/http/HttpSending.hpp>
#include <boxpp/service/http/KeyAuthorization.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

bool authorizeKey(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const HttpCredential& given, const std::string& key) noexcept
{
  if (!given.value)
  {
    if (httpLog401Enabled())
    {
      spdlog::warn("[http] 401 missing key ({}): {} {}", given.where, req.methodName(), req.path());
    }

    sendHttpError(res, Pistache::Http::Code::Unauthorized, given.where + " required");
    return false;
  }

  if (*given.value != key)
  {
    if (httpLog401Enabled())
    {
      spdlog::warn("[http] 401 invalid key: {} {}", req.methodName(), req.path());
    }

    sendHttpError(res, Pistache::Http::Code::Unauthorized, "Invalid API key");
    return false;
  }

  return true;
}

} // namespace boxpp
