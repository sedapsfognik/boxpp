#include <cstdint>
#include <string>

#include <boxpp/service/LogPreview.hpp>
#include <boxpp/service/RequestUuid.hpp>
#include <boxpp/service/http/HttpLogging.hpp>
#include <spdlog/spdlog.h>

#include <string_view>

namespace boxpp
{

HttpSettings::CPtr& threadHttpSettings() noexcept
{
  thread_local HttpSettings::CPtr settings;
  return settings;
}

bool httpLogRequestEnabled() noexcept
{
  const HttpSettings::CPtr& settings = threadHttpSettings();
  return settings && settings->log_request().value_or(false);
}

bool httpLog200Enabled() noexcept
{
  const HttpSettings::CPtr& settings = threadHttpSettings();
  return settings && settings->log_200().value_or(false);
}

bool httpLog400Enabled() noexcept
{
  const HttpSettings::CPtr& settings = threadHttpSettings();
  return settings && settings->log_400().value_or(false);
}

bool httpLog401Enabled() noexcept
{
  const HttpSettings::CPtr& settings = threadHttpSettings();
  return settings && settings->log_401().value_or(false);
}

bool httpLog404Enabled() noexcept
{
  const HttpSettings::CPtr& settings = threadHttpSettings();
  return settings && settings->log_404().value_or(false);
}

bool httpLog500Enabled() noexcept
{
  const HttpSettings::CPtr& settings = threadHttpSettings();
  return settings && settings->log_500().value_or(false);
}

bool httpLogEnabledFor(const std::int32_t httpCode) noexcept
{
  if (httpCode >= 500)
  {
    return httpLog500Enabled();
  }

  if (httpCode == 404)
  {
    return httpLog404Enabled();
  }

  if (httpCode == 401 || httpCode == 403)
  {
    return httpLog401Enabled();
  }

  if (httpCode >= 400)
  {
    return httpLog400Enabled();
  }

  return httpLog200Enabled();
}

void logHttpRequest(const bool enabled, const std::string_view method, const std::string_view path, const HttpRequest& req) noexcept
{
  if (!enabled)
  {
    return;
  }

  const std::string& body = req.body();
  if (body.empty())
  {
    spdlog::info("[http] request  {} {} ip={} request_uuid={}", method, path, req.clientIp(), threadRequestUuid());
  }
  else
  {
    spdlog::info("[http] request  {} {} ip={} request_uuid={} body={}", method, path, req.clientIp(), threadRequestUuid(), bodyPreview(body));
  }
}

void logHttpResponse(const bool enabled, const std::int32_t httpCode, const std::string& body) noexcept
{
  if (!enabled)
  {
    return;
  }

  if (httpCode >= 500)
  {
    if (body.empty())
    {
      spdlog::error("[http] response {}", httpCode);
    }
    else
    {
      spdlog::error("[http] response {} body={}", httpCode, bodyPreview(body));
    }
  }
  else if (httpCode >= 400)
  {
    if (body.empty())
    {
      spdlog::warn("[http] response {}", httpCode);
    }
    else
    {
      spdlog::warn("[http] response {} body={}", httpCode, bodyPreview(body));
    }
  }
  else
  {
    if (body.empty())
    {
      spdlog::info("[http] response {} (empty body)", httpCode);
    }
    else
    {
      spdlog::info("[http] response {} body={}", httpCode, bodyPreview(body));
    }
  }
}

const char* httpMethodName(const Pistache::Http::Method method) noexcept
{
  switch (method)
  {
    case Pistache::Http::Method::Get:
      return "GET";
    case Pistache::Http::Method::Post:
      return "POST";
    case Pistache::Http::Method::Put:
      return "PUT";
    case Pistache::Http::Method::Delete:
      return "DELETE";
    case Pistache::Http::Method::Patch:
      return "PATCH";
    default:
      return "HTTP";
  }
}

} // namespace boxpp
