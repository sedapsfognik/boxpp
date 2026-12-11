#include <algorithm>
#include <cctype>
#include <sstream>

#include <boxpp/service/HttpRoutes.hpp>
#include <nlohmann/json.hpp>

// Helper function to convert Pistache request headers to map
std::map<std::string, std::string> boxpp_extract_headers(const Pistache::Rest::Request& req)
{
  std::map<std::string, std::string> headerMap;
  const auto& headers = req.headers();
  // Iterate through all raw headers
  const auto& rawHeaders = headers.rawList();
  for (const auto& rawHeader : rawHeaders)
  {
    headerMap[rawHeader.first] = rawHeader.second.value();
  }
  return headerMap;
}

// Helper function to convert Pistache form data to map
std::map<std::string, std::string> boxpp_extract_form_data(const Pistache::Rest::Request& req)
{
  std::map<std::string, std::string> formDataMap;
  // Parse the request body as form data
  const auto& body = req.body();
  // Simple form parsing - split by & and =
  std::istringstream stream(body);
  std::string pair;
  while (std::getline(stream, pair, '&'))
  {
    const auto eqPos = pair.find('=');
    if (eqPos != std::string::npos)
    {
      const std::string key   = pair.substr(0, eqPos);
      const std::string value = pair.substr(eqPos + 1);
      formDataMap[key]        = value;
    }
  }
  return formDataMap;
}

// Extracts X-Request-Id from HTTP request headers (case-insensitive), or generates a fresh UUID.
std::string boxpp_extract_request_uuid(const Pistache::Rest::Request& req)
{
  const auto hdrs = boxpp_extract_headers(req);
  for (const auto& [key, val] : hdrs)
  {
    std::string lower = key;
    std::transform(lower.begin(),
                   lower.end(),
                   lower.begin(),
                   [](unsigned char c)
                   {
                     return std::tolower(c);
                   });
    if (lower == "x-request-id" && !val.empty())
    {
      return val;
    }
  }
  return boxpp_generate_request_uuid();
}

// Returns the client IP of an HTTP request (from X-Forwarded-For if present, else direct peer).
std::string boxpp_http_client_ip(const Pistache::Rest::Request& req)
{
  const auto hdrs = boxpp_extract_headers(req);
  for (const auto& [key, val] : hdrs)
  {
    std::string lower = key;
    std::transform(lower.begin(),
                   lower.end(),
                   lower.begin(),
                   [](unsigned char c)
                   {
                     return std::tolower(c);
                   });
    if (lower == "x-forwarded-for" && !val.empty())
    {
      // X-Forwarded-For may be a comma-separated list; take the first entry
      const auto comma = val.find(',');
      return comma != std::string::npos ? val.substr(0, comma) : val;
    }
  }
  return req.address().host();
}

void boxpp_log_http_request(bool enabled, std::string_view method, std::string_view path, const std::string& body, const std::string& clientIp)
{
  if (!enabled)
  {
    return;
  }
  const auto& uuid = boxpp_thread_request_uuid();
  if (body.empty())
  {
    spdlog::info("[http] request  {} {} ip={} request_uuid={}", method, path, clientIp, uuid);
  }
  else
  {
    spdlog::info("[http] request  {} {} ip={} request_uuid={} body={}", method, path, clientIp, uuid, boxpp_body_preview(body));
  }
}

void boxpp_log_http_response(bool enabled, std::int32_t httpCode, const std::string& body)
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
      spdlog::error("[http] response {} body={}", httpCode, boxpp_body_preview(body));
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
      spdlog::warn("[http] response {} body={}", httpCode, boxpp_body_preview(body));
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
      spdlog::info("[http] response {} body={}", httpCode, boxpp_body_preview(body));
    }
  }
}

HttpSettings::CPtr& boxpp_thread_http_settings()
{
  thread_local HttpSettings::CPtr settings;
  return settings;
}

// HTTP method name for handler logging.
const char* boxpp_http_method_name(Pistache::Http::Method method)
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

std::optional<std::vector<std::unique_ptr<boxpp::IDataReader>>> boxpp_read_json_list_body(const Pistache::Rest::Request& req,
                                                                                          Pistache::Http::ResponseWriter& res)
{
  nlohmann::json list;
  try
  {
    list = nlohmann::json::parse(req.body());
  }
  catch (const nlohmann::json::exception& e)
  {
    spdlog::warn("[http] 400 body is not JSON: {}", e.what());
    boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, std::string("Body validation error: not JSON: ") + e.what());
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
