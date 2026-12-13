#include <algorithm>
#include <cctype>
#include <sstream>

#include <boxpp/service/http/HttpRoutes.hpp>
#include <nlohmann/json.hpp>

void boxpp::logHttpRequest(bool enabled, std::string_view method, std::string_view path, const boxpp::HttpRequest& req) noexcept
{
  if (!enabled)
  {
    return;
  }
  const std::string& body     = req.body();
  const std::string& clientIp = req.clientIp();
  const auto& uuid            = boxpp::threadRequestUuid();
  if (body.empty())
  {
    spdlog::info("[http] request  {} {} ip={} request_uuid={}", method, path, clientIp, uuid);
  }
  else
  {
    spdlog::info("[http] request  {} {} ip={} request_uuid={} body={}", method, path, clientIp, uuid, boxpp::bodyPreview(body));
  }
}

void boxpp::logHttpResponse(bool enabled, std::int32_t httpCode, const std::string& body) noexcept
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
      spdlog::error("[http] response {} body={}", httpCode, boxpp::bodyPreview(body));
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
      spdlog::warn("[http] response {} body={}", httpCode, boxpp::bodyPreview(body));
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
      spdlog::info("[http] response {} body={}", httpCode, boxpp::bodyPreview(body));
    }
  }
}

HttpSettings::CPtr& boxpp::threadHttpSettings() noexcept
{
  thread_local HttpSettings::CPtr settings;
  return settings;
}

// HTTP method name for handler logging.
const char* boxpp::httpMethodName(Pistache::Http::Method method) noexcept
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

std::optional<std::vector<std::unique_ptr<boxpp::IDataReader>>> boxpp::readJsonListBody(const boxpp::HttpRequest& req,
                                                                                        Pistache::Http::ResponseWriter& res) noexcept
{
  const auto list = nlohmann::json::parse(req.body(), nullptr, /*allow_exceptions=*/false);
  if (list.is_discarded())
  {
    spdlog::warn("[http] 400 body is not JSON");
    boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, "Body validation error: not JSON");
    return std::nullopt;
  }
  if (!list.is_array())
  {
    spdlog::warn("[http] 400 body is not a JSON list");
    boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, "Body validation error: the body is a JSON list");
    return std::nullopt;
  }
  std::vector<std::unique_ptr<boxpp::IDataReader>> readers;
  readers.reserve(list.size());
  for (const auto& element : list)
  {
    readers.push_back(std::make_unique<boxpp::NlohmannJsonReader>(element));
  }
  return readers;
}
