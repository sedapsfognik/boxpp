#pragma once

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>
#include <boxpp/boxpp.hpp>
#include <boxpp/service/ApiKeyAuthorization.hpp>
#include <boxpp/service/HttpResponse.hpp>
#include <boxpp/service/JwtAuthorization.hpp>
#include <boxpp/service/LogPreview.hpp>
#include <nlohmann/json.hpp>
#include <pistache/router.h>
#include <settings/HttpSettings.hpp>
#include <spdlog/spdlog.h>

#include <string_view>
#include <type_traits>

// Helper function to convert Pistache request headers to map
inline std::map<std::string, std::string> boxpp_extract_headers(const Pistache::Rest::Request& req)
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
inline std::map<std::string, std::string> boxpp_extract_form_data(const Pistache::Rest::Request& req)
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

template<typename T>
struct boxpp_is_list : std::false_type
{
};

template<typename T>
struct boxpp_is_list<std::vector<T>> : std::true_type
{
};

// A list response (array<Model> in the spec): each element written by the element's validator.
template<typename Model, typename Validator>
inline std::string boxpp_serialize_list(const std::vector<Model>& models, std::string_view mimeType)
{
  boxpp::ensureNlohmannJsonWriterRegistered();
  auto list = nlohmann::json::array();
  for (const auto& model : models)
  {
    const auto writeResult = Validator::template write<nlohmann::json>(model, mimeType);
    if (writeResult.error)
    {
      throw std::runtime_error("Serialization error: " + *writeResult.error);
    }
    list.push_back(*writeResult.data);
  }
  return list.dump();
}

// Serializes a model with the writer its MIME type names; a list response (std::vector<Model>)
// element by element.
template<typename Model, typename Validator>
inline std::string boxpp_serialize_model(const Model& model, std::string_view mimeType)
{
  if constexpr (boxpp_is_list<Model>::value)
  {
    return boxpp_serialize_list<typename Model::value_type, Validator>(model, mimeType);
  }
  else
  {
    if (mimeType == "application/json")
    {
      boxpp::ensureNlohmannJsonWriterRegistered();
      const auto writeResult = Validator::template write<nlohmann::json>(model, mimeType);
      if (writeResult.error)
      {
        throw std::runtime_error("Serialization error: " + *writeResult.error);
      }
      return writeResult.data->dump();
    }
    // Fallback for protobuf or other MIME types
    const auto writeResult = Validator::template write<std::string>(model, mimeType);
    if (writeResult.error)
    {
      throw std::runtime_error("Serialization error: " + *writeResult.error);
    }
    return *writeResult.data;
  }
}

// Overload for compatibility with existing code (validator instance not used)
template<typename Model, typename Validator>
inline std::string boxpp_serialize_model(const Model& model, Validator&, std::string_view mimeType)
{
  return boxpp_serialize_model<Model, Validator>(model, mimeType);
}

// Returns the current thread id as a decimal string.
inline std::string boxpp_thread_id_str()
{
  std::ostringstream oss;
  oss << std::this_thread::get_id();
  return oss.str();
}

// Generates a random UUID v4 string (xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx).
inline std::string boxpp_generate_request_uuid()
{
  static thread_local std::mt19937 rng(
    []
    {
      return static_cast<std::mt19937::result_type>(std::chrono::steady_clock::now().time_since_epoch().count() ^
                                                    std::hash<std::thread::id>{}(std::this_thread::get_id()));
    }());
  std::uniform_int_distribution<uint32_t> dist;
  const auto a  = dist(rng);
  const auto b  = dist(rng);
  const auto c  = (dist(rng) & 0x0FFFu) | 0x4000u; // version 4
  const auto d  = (dist(rng) & 0x3FFFu) | 0x8000u; // variant 10xx
  const auto e1 = dist(rng);
  const auto e2 = dist(rng) & 0xFFFFu;
  char buf[37];
  std::snprintf(buf, sizeof(buf), "%08x-%04x-%04x-%04x-%04x%08x", a, b & 0xFFFFu, c, d, e2, e1);
  return buf;
}

// Thread-local storage for the current request UUID.
// Set at the start of every HTTP / WebSocket request; read by
// boxpp_inject_debug_data so it appears in every response automatically.
inline std::string& boxpp_thread_request_uuid()
{
  thread_local std::string s;
  return s;
}

// Extracts X-Request-Id from HTTP request headers (case-insensitive), or generates a fresh UUID.
inline std::string boxpp_extract_request_uuid(const Pistache::Rest::Request& req)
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
inline std::string boxpp_http_client_ip(const Pistache::Rest::Request& req)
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

// Inject debug_data into a JSON response string.
// Automatically includes request_uuid from boxpp_thread_request_uuid() when set.
inline std::string boxpp_inject_debug_data(const std::string& jsonStr, double handler_fn_ms)
{
  try
  {
    auto json = nlohmann::json::parse(jsonStr);
    if (!json.is_object())
    {
      return jsonStr; // a list response carries no debug_data
    }
    json["debug_data"] = {{"handler_fn_ms", static_cast<int64_t>(handler_fn_ms)}, {"thread_id", boxpp_thread_id_str()}};
    const auto& uuid   = boxpp_thread_request_uuid();
    if (!uuid.empty())
    {
      json["debug_data"]["request_uuid"] = uuid;
    }
    return json.dump();
  }
  catch (...)
  {
    return jsonStr;
  }
}

// Create a JSON error response with debug_data.
// Automatically includes request_uuid from boxpp_thread_request_uuid() when set.
inline std::string boxpp_make_error_response(const std::string& error, double handler_fn_ms)
{
  nlohmann::json json = nlohmann::json::parse(boxpp::httpErrorJson(error));
  json["debug_data"]  = {{"handler_fn_ms", static_cast<int64_t>(handler_fn_ms)}, {"thread_id", boxpp_thread_id_str()}};
  const auto& uuid    = boxpp_thread_request_uuid();
  if (!uuid.empty())
  {
    json["debug_data"]["request_uuid"] = uuid;
  }
  return json.dump();
}

// ---------------------------------------------------------------------------
// Per-category HTTP logging, gated by HttpSettings flags:
//   log_request  — inbound request (method, path, body)     @ info
//   log_200      — successful (2xx) responses               @ info
//   log_400      — Bad Request (validation failures)        @ warn
//   log_401      — Unauthorized (auth failures)             @ warn
//   log_404      — Not Found (no matching route)            @ warn
//   log_500      — Internal Server Error (uncaught throws)  @ error
// Bodies are previewed by boxpp_body_preview (LogPreview.hpp): text in any
// language stays readable, control bytes and invalid UTF-8 are escaped as \xHH,
// capped at 8 KB.
// Headers are deliberately never logged to avoid leaking auth tokens.
// ---------------------------------------------------------------------------
inline void boxpp_log_http_request(bool enabled, std::string_view method, std::string_view path, const std::string& body, const std::string& clientIp = {})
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

inline void boxpp_log_http_response(bool enabled, std::int32_t httpCode, const std::string& body)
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

// The settings of the HTTP server handling the current request. A service may
// run several HTTP servers (resources.http), each with its own logging flags
// and keys; the route lambda bound to a server sets this before running the
// handler, which runs synchronously on that server's worker thread.
inline HttpSettings::CPtr& boxpp_thread_http_settings()
{
  thread_local HttpSettings::CPtr settings;
  return settings;
}

// Per-category HTTP logging flag helpers, for the server handling the current
// request. The service parameter is kept for the call sites' sake.
template<typename Service>
inline bool boxpp_http_log_request_enabled(const Service*)
{
  const auto& c = boxpp_thread_http_settings();
  return c && c->log_request().value_or(false);
}

template<typename Service>
inline bool boxpp_http_log_200_enabled(const Service*)
{
  const auto& c = boxpp_thread_http_settings();
  return c && c->log_200().value_or(false);
}

template<typename Service>
inline bool boxpp_http_log_400_enabled(const Service*)
{
  const auto& c = boxpp_thread_http_settings();
  return c && c->log_400().value_or(false);
}

template<typename Service>
inline bool boxpp_http_log_401_enabled(const Service*)
{
  const auto& c = boxpp_thread_http_settings();
  return c && c->log_401().value_or(false);
}

template<typename Service>
inline bool boxpp_http_log_404_enabled(const Service*)
{
  const auto& c = boxpp_thread_http_settings();
  return c && c->log_404().value_or(false);
}

template<typename Service>
inline bool boxpp_http_log_500_enabled(const Service*)
{
  const auto& c = boxpp_thread_http_settings();
  return c && c->log_500().value_or(false);
}

// Selects the per-category enabled flag based on the HTTP status code.
template<typename Service>
inline bool boxpp_should_log_response(const Service* s, std::int32_t code)
{
  if (code >= 500)
  {
    return boxpp_http_log_500_enabled(s);
  }
  if (code == 404)
  {
    return boxpp_http_log_404_enabled(s);
  }
  if (code == 401 || code == 403)
  {
    return boxpp_http_log_401_enabled(s);
  }
  if (code >= 400)
  {
    return boxpp_http_log_400_enabled(s);
  }
  return boxpp_http_log_200_enabled(s);
}

namespace boxpp
{
// Dummy proto message used as REQUEST_PROTO for JSON-only endpoints.
// BOXPP_VALIDATE_body references _REQUEST_PROTO unconditionally (compile-time),
// so JSON endpoints must define it even though the proto branch is never taken.
struct NullProtoMessage
{
  bool ParseFromString(const std::string&)
  {
    return false;
  }
};
} // namespace boxpp

// ---------------------------------------------------------------------------
// Uniform handler-invocation logging.
//
// ScopedHandlerLog brackets a single handler invocation: it logs
// "[category] label started" on construction and "[category] label finished in
// <N> ms" on destruction. The route-binding macros for every subsystem
// (HTTP / WebSocket / RabbitMQ / Telegram) wrap each handler in one of these so
// that start / end / execution-time logging is automatic and uniform — the same
// behaviour the chron scheduler already provides for jobs. Handler bodies hold
// business logic only.
// ---------------------------------------------------------------------------
namespace boxpp
{
class ScopedHandlerLog
{
public:
  ScopedHandlerLog(std::string_view /*category*/, std::string /*label*/)
  {
  }

  ~ScopedHandlerLog() = default;

  ScopedHandlerLog(const ScopedHandlerLog&)            = delete;
  ScopedHandlerLog& operator=(const ScopedHandlerLog&) = delete;
};
} // namespace boxpp

// HTTP method name for handler logging.
inline const char* boxpp_http_method_name(Pistache::Http::Method method)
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

// Not-found (no matching route) handler shared by every HTTP service.
//
// Registered via Router::addNotFoundHandler so that requests which do not match
// any registered route are still logged — at warning level so failed routing
// stands out — instead of being silently 404'd by Pistache's default handler.
// The request/response bodies are additionally logged when
// HttpSettings.log_request_response is enabled (same gating as matched routes).
// Returns a small JSON 404 body. Templated so it is only instantiated where the
// service type is complete (the route-macro call site), keeping this header free
// of BaseService.
template<typename Service>
inline Pistache::Rest::Route::Result boxpp_handle_not_found(const Service* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)
{
  const char* const method = boxpp_http_method_name(req.method());
  if (boxpp_http_log_404_enabled(self))
  {
    spdlog::warn("[http] no matching route: {} {} -> 404", method, req.resource());
  }
  boxpp_log_http_request(boxpp_http_log_request_enabled(self), method, req.resource(), req.body(), boxpp_http_client_ip(req));
  const std::string body = boxpp::httpErrorJson("Not Found");
  boxpp_log_http_response(boxpp_http_log_404_enabled(self), 404, body);
  res.send(Pistache::Http::Code::Not_Found, body, Pistache::Http::Mime::MediaType::fromString("application/json"));
  return Pistache::Rest::Route::Result::Ok;
}

// Helper macros for generating unique identifiers inside other macros.
// Used to avoid ODR violations when the same handler function is bound to
// multiple routes (e.g. overloaded handlers with different body models).
#define BOXPP_CONCAT_INNER(a, b) a##b
#define BOXPP_CONCAT(a, b) BOXPP_CONCAT_INNER(a, b)

// The HTTP server an endpoint is served on — a resources.http name from the
// service spec, set by the generated endpoint header (`server:`). A route
// macro used without an endpoint header gets "": the service's only server.
#define BOXPP_HTTP_CURRENT_SERVER BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _SERVER))
#define BOXPP_ENDPOINT_BOXPP_CURRENT_ENDPOINT_SERVER ""

// Validation code generators for each parameter type
#define BOXPP_VALIDATE_headers(Model, req, res)                                                                                                                \
  Model headers;                                                                                                                                               \
  const auto headerMap   = boxpp_extract_headers(req);                                                                                                         \
  const auto headerError = headers.validate(boxpp::PistacheHeaderReader(headerMap));                                                                           \
  if (headerError)                                                                                                                                             \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self))                                                                                                                      \
      spdlog::warn("[http] 400 header validation: {}", *headerError);                                                                                          \
    boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, std::string("Header validation error: ") + *headerError);                                     \
    return;                                                                                                                                                    \
  }

// Template helper that dispatches body parsing at compile time.
// When IsProto=false the proto branch is discarded by if constexpr and never
// instantiated, so ProtoType does not need to be a google::protobuf::Message.
template<bool IsProto, typename Model, typename Validator, typename ProtoType>
inline std::shared_ptr<Model> boxpp_parse_body(const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter& res)
{
  if constexpr (IsProto)
  {
    ProtoType protoMsg;
    if (!protoMsg.ParseFromString(req.body()))
    {
      boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, "Failed to parse protobuf request body");
      return nullptr;
    }
    boxpp::ProtobufMessageReader reader(protoMsg);
    const auto [model, error] = Validator::create(reader);
    if (error)
    {
      spdlog::warn("[http] 400 body validation failed: {}", *error);
      boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, std::string("Body validation error: ") + *error);
      return nullptr;
    }
    return model;
  }
  else
  {
    const auto [model, error] = Validator::template create<boxpp::NlohmannJsonReader>(req.body());
    if (error)
    {
      spdlog::warn("[http] 400 body validation failed: {}", *error);
      boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, std::string("Body validation error: ") + *error);
      return nullptr;
    }
    return model;
  }
}

// A list body (array<Model> in the spec): a JSON array, each element validated as a Model. Any
// invalid element fails the request (400, naming the element's index); an empty list is valid.
template<typename Model, typename Validator>
inline std::optional<std::vector<std::shared_ptr<Model>>> boxpp_parse_body_items(const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter& res)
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
  std::vector<std::shared_ptr<Model>> items;
  items.reserve(list.size());
  for (std::size_t i = 0; i < list.size(); ++i)
  {
    const auto [model, error] = Validator::template create<boxpp::NlohmannJsonReader>(list[i].dump());
    if (error)
    {
      spdlog::warn("[http] 400 body validation failed: [{}] {}", i, *error);
      boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, "Body validation error: [" + std::to_string(i) + "] " + *error);
      return std::nullopt;
    }
    items.push_back(model);
  }
  return items;
}

#define BOXPP_VALIDATE_items(Model, req, res)                                                                                                                  \
  static_assert(BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _REQUEST_ARRAY)),                                                           \
                "`items` is a list body: the spec's body must be `application/json: array<Model>`");                                                           \
  const auto itemsParsed_ = boxpp_parse_body_items<Model, Model##Validator>(req, res);                                                                         \
  if (!itemsParsed_)                                                                                                                                           \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }                                                                                                                                                            \
  const std::vector<std::shared_ptr<Model>>& items = *itemsParsed_;

#define BOXPP_VALIDATE_body(Model, req, res)                                                                                                                   \
  static_assert(!BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _REQUEST_ARRAY)),                                                          \
                "the spec's body is a list (`array<Model>`): take it as `items`, BOXPP_HTTP(Service, Model, items)");                                          \
  const std::shared_ptr<Model> body =                                                                                                                          \
    boxpp_parse_body<(std::string_view(BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _REQUEST_MIME))) ==                                  \
                      std::string_view("application/x-protobuf")),                                                                                             \
                     Model,                                                                                                                                    \
                     Model##Validator,                                                                                                                         \
                     BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _REQUEST_PROTO))>(req, res);                                           \
  if (!body)                                                                                                                                                   \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }

#define BOXPP_VALIDATE_multipart(Model, req, res)                                                                                                              \
  const auto formDataMap = boxpp_extract_form_data(req);                                                                                                       \
  boxpp::PistacheFormDataReader multipartReader_(formDataMap);                                                                                                 \
  const auto [multipart, multipartError_] = Model##Validator::create(multipartReader_);                                                                        \
  if (multipartError_)                                                                                                                                         \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self))                                                                                                                      \
      spdlog::warn("[http] 400 multipart validation: {}", *multipartError_);                                                                                   \
    boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, std::string("Multipart validation error: ") + *multipartError_);                              \
    return;                                                                                                                                                    \
  }

#define BOXPP_VALIDATE_query(Model, req, res)                                                                                                                  \
  boxpp::UrlParamsReader queryReader_(req.query().as_str());                                                                                                   \
  const auto [query, queryError_] = Model##Validator::create(queryReader_);                                                                                    \
  if (queryError_)                                                                                                                                             \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self))                                                                                                                      \
      spdlog::warn("[http] 400 query validation: {}", *queryError_);                                                                                           \
    boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, std::string("Query validation error: ") + *queryError_);                                      \
    return;                                                                                                                                                    \
  }

#define BOXPP_VALIDATE_pathParams(Model, req, res, pathPattern)                                                                                                \
  const std::string actualPath_  = req.resource();                                                                                                             \
  const std::string queryString_ = req.query().as_str();                                                                                                       \
  boxpp::UrlParamsReader pathParamsReader_(pathPattern, actualPath_, queryString_);                                                                            \
  const auto [pathParams, pathParamsError_] = Model##Validator::create(pathParamsReader_);                                                                     \
  if (pathParamsError_)                                                                                                                                        \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self))                                                                                                                      \
      spdlog::warn("[http] 400 path param validation: {}", *pathParamsError_);                                                                                 \
    boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, std::string("Path parameter validation error: ") + *pathParamsError_);                        \
    return;                                                                                                                                                    \
  }

// Query validation with path pattern - validates both path params and query
// string as one model
#define BOXPP_VALIDATE_query_with_path(Model, req, res, pathPattern)                                                                                           \
  const std::string actualPath_  = req.resource();                                                                                                             \
  const std::string queryString_ = req.query().as_str();                                                                                                       \
  boxpp::UrlParamsReader queryReader_(pathPattern, actualPath_, queryString_);                                                                                 \
  const auto [query, queryError_] = Model##Validator::create(queryReader_);                                                                                    \
  if (queryError_)                                                                                                                                             \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self))                                                                                                                      \
      spdlog::warn("[http] 400 query validation: {}", *queryError_);                                                                                           \
    boxpp::sendHttpError(res, Pistache::Http::Code::Bad_Request, std::string("Query validation error: ") + *queryError_);                                      \
    return;                                                                                                                                                    \
  }

// Handler argument passers
#define BOXPP_PASS_headers headers
#define BOXPP_PASS_body body
#define BOXPP_PASS_items items
#define BOXPP_PASS_multipart multipart
#define BOXPP_PASS_query query
#define BOXPP_PASS_pathParams pathParams

// Authorization helpers - empty by default, can be overridden per endpoint
#define BOXPP_NO_AUTH(req, res, authSettings) /* No authorization required */
#define BOXPP_AUTH_jwt(req, res, authSettings) BOXPP_AUTHORIZE_JWT(req, res, authSettings)
#define BOXPP_AUTH_api_key(req, res, authSettings) BOXPP_AUTHORIZE_API_KEY(req, res, authSettings)

// Helper to expand BOXPP_CURRENT_ENDPOINT before token pasting
#define BOXPP_ENDPOINT_AUTH_CHECK_INDIRECT(endpoint) BOXPP_ENDPOINT_##endpoint##_AUTH_CHECK
#define BOXPP_ENDPOINT_AUTH_CHECK(endpoint) BOXPP_ENDPOINT_AUTH_CHECK_INDIRECT(endpoint)

// Generic routing helpers and macros shared by boxpp-based services.
// Each service translation unit instantiates its own route registry
// and route bindings by using these macros with its service type.

// Define per-service route types and a registry function:
//   BOXPP_DEFINE_ROUTE_TYPES(MyService, myServiceRoutes);
// This creates an anonymous-namespace HandlerFn, RouteDef, and
//   std::vector<RouteDef>& myServiceRoutes();
#define BOXPP_DEFINE_ROUTE_TYPES(ServiceType, RegistryName)                                                                                                    \
  using ServiceType##_HandlerFn = std::function<void(ServiceType*, const Pistache::Rest::Request&, Pistache::Http::ResponseWriter)>;                           \
  struct ServiceType##_RouteDef                                                                                                                                \
  {                                                                                                                                                            \
    Pistache::Http::Method method;                                                                                                                             \
    const char* path;                                                                                                                                          \
    ServiceType##_HandlerFn handler;                                                                                                                           \
    const char* server = ""; /* resources.http name; "" = the only server */                                                                                   \
  };                                                                                                                                                           \
  inline std::vector<ServiceType##_RouteDef>& RegistryName()                                                                                                   \
  {                                                                                                                                                            \
    static std::vector<ServiceType##_RouteDef> routes;                                                                                                         \
    return routes;                                                                                                                                             \
  }                                                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  using HandlerFn = ServiceType##_HandlerFn;                                                                                                                   \
  using RouteDef  = ServiceType##_RouteDef;                                                                                                                    \
  }

// Define the registry function - to be defined in the main service .cpp file
// #define BOXPP_DEFINE_ROUTE_REGISTRY(ServiceType, RegistryName) \
//   std::vector<RouteDef>& RegistryName() { \
//     static std::vector<RouteDef> routes; \
//     return routes; \
//   }

// Old composable POST route macros (kept for backward compatibility if needed)
// These are not used with the new BOXPP_ROUTES_FOR pattern

// Context-aware route macros - define service/registry once, use shorter syntax
// Usage in main service file:
//   BOXPP_ROUTES_FOR(MyService)
// Usage in separate route implementation files:
//   BOXPP_ROUTES_CONTEXT(MyService)
//   BOXPP_POST("/path", HeaderModel, headers, BodyModel, body,
//   Pistache::Http::ResponseWriter, response) { ... }

// Macro to declare route context (can be used in multiple files)
#define BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                      \
  BOXPP_DEFINE_ROUTE_TYPES(ServiceType, ServiceType##Routes)                                                                                                   \
  namespace boxpp_route_ctx                                                                                                                                    \
  {                                                                                                                                                            \
  using CurrentService = ServiceType;                                                                                                                          \
  inline auto& currentRegistry()                                                                                                                               \
  {                                                                                                                                                            \
    return ServiceType##Routes();                                                                                                                              \
  }                                                                                                                                                            \
  inline void addRoute(const char* server, ServiceType##_RouteDef route)                                                                                       \
  {                                                                                                                                                            \
    route.server = server;                                                                                                                                     \
    ServiceType##Routes().push_back(std::move(route));                                                                                                         \
  }                                                                                                                                                            \
  }

// Helper to bind all registered routes to a router
// Used in the generated setupHttpRoutes() implementation
// Binds the routes of one HTTP server (a resources.http name): the generated
// setupHttpRoutes() calls it once per server the service declares.
#define BOXPP_BIND_REGISTERED_HTTP_ROUTES(ServiceType, router, serverName)                                                                                     \
  {                                                                                                                                                            \
    const std::string boxppHttpServer_          = (serverName);                                                                                                \
    const HttpSettings::CPtr boxppHttpSettings_ = getHttpSettings(boxppHttpServer_);                                                                           \
    const bool boxppHttpOnlyServer_             = getDeclaredResources().http.size() == 1;                                                                     \
    for (const auto& route : ServiceType##Routes())                                                                                                            \
    {                                                                                                                                                          \
      if (route.server[0] == '\0' && !boxppHttpOnlyServer_)                                                                                                    \
      {                                                                                                                                                        \
        spdlog::warn(                                                                                                                                          \
          "[http] {} {} names no server and the service has several; not bound to '{}'", boxpp_http_method_name(route.method), route.path, boxppHttpServer_);  \
        continue;                                                                                                                                              \
      }                                                                                                                                                        \
      if (route.server[0] != '\0' && boxppHttpServer_ != route.server)                                                                                         \
      {                                                                                                                                                        \
        continue;                                                                                                                                              \
      }                                                                                                                                                        \
      router.addRoute(                                                                                                                                         \
        route.method,                                                                                                                                          \
        route.path,                                                                                                                                            \
        [this, &route, boxppHttpSettings_](const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res) -> Pistache::Rest::Route::Result            \
        {                                                                                                                                                      \
          boxpp_thread_http_settings() = boxppHttpSettings_;                                                                                                   \
          boxpp_thread_request_uuid()  = boxpp_extract_request_uuid(req);                                                                                      \
          boxpp::ScopedHandlerLog boxppHandlerLog_("http", std::string(boxpp_http_method_name(route.method)) + " " + route.path);                              \
          boxpp_log_http_request(                                                                                                                              \
            boxpp_http_log_request_enabled(this), boxpp_http_method_name(route.method), route.path, req.body(), boxpp_http_client_ip(req));                    \
          try                                                                                                                                                  \
          {                                                                                                                                                    \
            route.handler(this, req, std::move(res));                                                                                                          \
          }                                                                                                                                                    \
          catch (const std::exception& e)                                                                                                                      \
          {                                                                                                                                                    \
            if (boxpp_http_log_500_enabled(this))                                                                                                              \
              spdlog::error(                                                                                                                                   \
                "[http] uncaught exception in {} {} (raw handler, no response sent): {}", boxpp_http_method_name(route.method), route.path, e.what());         \
          }                                                                                                                                                    \
          catch (...)                                                                                                                                          \
          {                                                                                                                                                    \
            if (boxpp_http_log_500_enabled(this))                                                                                                              \
              spdlog::error("[http] unknown exception in {} {} (raw handler, no response sent)", boxpp_http_method_name(route.method), route.path);            \
          }                                                                                                                                                    \
          return Pistache::Rest::Route::Result::Ok;                                                                                                            \
        });                                                                                                                                                    \
    }                                                                                                                                                          \
    router.addNotFoundHandler(                                                                                                                                 \
      [this, boxppHttpSettings_](const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                                       \
      {                                                                                                                                                        \
        boxpp_thread_http_settings() = boxppHttpSettings_;                                                                                                     \
        return boxpp_handle_not_found(this, req, std::move(res));                                                                                              \
      });                                                                                                                                                      \
  }

// Typed handlers: an exception thrown by the handler body becomes a 500 Error, sent while the
// route lambda still owns the ResponseWriter. The exception text is logged, never sent.
template<typename Service>
inline void boxpp_log_handler_exception(const Service* self, const Pistache::Rest::Request& req, const char* what)
{
  if (boxpp_http_log_500_enabled(self))
  {
    spdlog::error("[http] 500 uncaught exception in {} {}: {}", boxpp_http_method_name(req.method()), req.resource(), what);
  }
}

#define BOXPP_INVOKE_TYPED_HANDLER(call)                                                                                                                       \
  [&]() -> std::optional<std::decay_t<decltype(call)>>                                                                                                         \
  {                                                                                                                                                            \
    try                                                                                                                                                        \
    {                                                                                                                                                          \
      return call;                                                                                                                                             \
    }                                                                                                                                                          \
    catch (const std::exception& e)                                                                                                                            \
    {                                                                                                                                                          \
      boxpp_log_handler_exception(self, req, e.what());                                                                                                        \
    }                                                                                                                                                          \
    catch (...)                                                                                                                                                \
    {                                                                                                                                                          \
      boxpp_log_handler_exception(self, req, "unknown exception");                                                                                             \
    }                                                                                                                                                          \
    return std::nullopt;                                                                                                                                       \
  }()

// Helper macros for parameter types in handler signatures
#define BOXPP_PARAM_TYPE_headers(Model) const Model&
#define BOXPP_PARAM_TYPE_body(Model) std::shared_ptr<Model>
#define BOXPP_PARAM_TYPE_items(Model) const std::vector<std::shared_ptr<Model>>&
#define BOXPP_PARAM_TYPE_multipart(Model) std::shared_ptr<Model>
#define BOXPP_PARAM_TYPE_query(Model) std::shared_ptr<Model>
#define BOXPP_PARAM_TYPE_pathParams(Model) std::shared_ptr<Model>

// Helper macro: send the handler's response (its status, body and media type), debug_data added to a
// JSON object body; no response (the handler threw) is a 500 Error.
#define BOXPP_SEND_TYPED_RESPONSE(result, res, handler_fn_ms)                                                                                                  \
  if (!result)                                                                                                                                                 \
  {                                                                                                                                                            \
    const std::string boxppErrBody_ = boxpp_make_error_response("Internal server error", handler_fn_ms);                                                       \
    boxpp_log_http_response(boxpp_should_log_response(self, 500), 500, boxppErrBody_);                                                                         \
    res.send(Pistache::Http::Code::Internal_Server_Error, boxppErrBody_, Pistache::Http::Mime::MediaType::fromString("application/json"));                     \
  }                                                                                                                                                            \
  else                                                                                                                                                         \
  {                                                                                                                                                            \
    const auto boxppStatus_      = static_cast<std::int32_t>(result->code());                                                                                  \
    const std::string boxppBody_ = result->mime() == "application/json" ? boxpp_inject_debug_data(result->body(), handler_fn_ms) : result->body();             \
    const bool boxppLog_         = boxppStatus_ < 300 ? boxpp_http_log_200_enabled(self) : boxpp_should_log_response(self, boxppStatus_);                      \
    boxpp_log_http_response(boxppLog_, boxppStatus_, boxppBody_);                                                                                              \
    if (result->mime().empty())                                                                                                                                \
    {                                                                                                                                                          \
      res.send(result->code());                                                                                                                                \
    }                                                                                                                                                          \
    else                                                                                                                                                       \
    {                                                                                                                                                          \
      res.send(result->code(), boxppBody_, Pistache::Http::Mime::MediaType::fromString(result->mime()));                                                       \
    }                                                                                                                                                          \
  }

// ---------------------------------------------------------------------------
// BOXPP_HTTP — the handler of one endpoint (`http/<server>/<method>/<path>` in
// the spec). The server, method and path come from the included endpoint
// header; the macro lists only the validated parameters, each a model and its
// kind (body | items | headers | query | multipart | pathParams); `items` is a list
// body (`application/json: array<Model>`), passed as a vector of models:
//
//   #include "generated/cpp/service/MyService/endpoints/HttpAdminGetNotesPublicId.hpp"
//   BOXPP_HTTP(MyService, NoteHeaders, headers, NoteRef, query)
//   {
//     return Result::ok(note);          // Result: the endpoint's declared statuses
//   }
//
// Authorization, validation (400 on failure), timing and the response are
// handled around the body; a `query` model also receives the path parameters
// ({name} in the spec's path).
// ---------------------------------------------------------------------------

#define BOXPP_HTTP_CURRENT(suffix) BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, suffix))
#define BOXPP_HTTP_CURRENT_METHOD BOXPP_HTTP_CURRENT(_METHOD)
#define BOXPP_HTTP_CURRENT_ROUTE BOXPP_HTTP_CURRENT(_ROUTE)
#define BOXPP_HTTP_CURRENT_PATTERN BOXPP_HTTP_CURRENT(_PATTERN)
#define BOXPP_HTTP_RESULT_ BOXPP_HTTP_CURRENT(_RESULT)

// Validation of one parameter kind (declares the parameter's variable).
#define BOXPP_HTTP_VALIDATE_headers(Model) BOXPP_VALIDATE_headers(Model, req, res);
#define BOXPP_HTTP_VALIDATE_body(Model) BOXPP_VALIDATE_body(Model, req, res);
#define BOXPP_HTTP_VALIDATE_items(Model) BOXPP_VALIDATE_items(Model, req, res);
#define BOXPP_HTTP_VALIDATE_multipart(Model) BOXPP_VALIDATE_multipart(Model, req, res);
#define BOXPP_HTTP_VALIDATE_query(Model) BOXPP_VALIDATE_query_with_path(Model, req, res, std::string(BOXPP_HTTP_CURRENT_PATTERN));
#define BOXPP_HTTP_VALIDATE_pathParams(Model) BOXPP_VALIDATE_pathParams(Model, req, res, std::string(BOXPP_HTTP_CURRENT_PATTERN));

// The registration shared by every arity: VALIDATE declares the parameters,
// ARGS is the parenthesized call of the handler.
// clang-format off
#define BOXPP_HTTP_REGISTER_(VALIDATE, ARGS)                                                                                        \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                          \
  {                                                                                                                                 \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                             \
    {                                                                                                                               \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                         \
        { BOXPP_HTTP_CURRENT_METHOD,                                                                                                \
          BOXPP_HTTP_CURRENT_ROUTE,                                                                                                 \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)         \
          {                                                                                                                         \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                      \
            VALIDATE                                                                                                                \
            const auto boxpp_t0_         = std::chrono::steady_clock::now();                                                        \
            const auto result            = BOXPP_INVOKE_TYPED_HANDLER(reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler ARGS); \
            const auto boxpp_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_t0_).count(); \
            BOXPP_SEND_TYPED_RESPONSE(result, res, boxpp_handler_ms_)                                                               \
          } });                                                                                                                     \
    }                                                                                                                               \
  };                                                                                                                                \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);

#define BOXPP_HTTP_PARAM_(model, kind) BOXPP_PARAM_TYPE_##kind(model) BOXPP_PASS_##kind

#define BOXPP_HTTP_0(ServiceType)                                                                                                   \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                 \
  namespace                                                                                                                         \
  {                                                                                                                                 \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                     \
  {                                                                                                                                 \
    using Result = BOXPP_HTTP_RESULT_;                                                                                              \
    BOXPP_HTTP_RESULT_ handler();                                                                                                   \
  };                                                                                                                                \
  BOXPP_HTTP_REGISTER_(, ())                                                                                                        \
  }                                                                                                                                 \
  BOXPP_HTTP_RESULT_ BOXPP_CONCAT(RouteHelper_, __LINE__)::handler()

#define BOXPP_HTTP_1(ServiceType, m1, k1)                                                                                           \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                 \
  namespace                                                                                                                         \
  {                                                                                                                                 \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                     \
  {                                                                                                                                 \
    using Result = BOXPP_HTTP_RESULT_;                                                                                              \
    BOXPP_HTTP_RESULT_ handler(BOXPP_HTTP_PARAM_(m1, k1));                                                                          \
  };                                                                                                                                \
  BOXPP_HTTP_REGISTER_(BOXPP_HTTP_VALIDATE_##k1(m1), (BOXPP_PASS_##k1))                                                             \
  }                                                                                                                                 \
  BOXPP_HTTP_RESULT_ BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(BOXPP_HTTP_PARAM_(m1, k1))

#define BOXPP_HTTP_2(ServiceType, m1, k1, m2, k2)                                                                                   \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                 \
  namespace                                                                                                                         \
  {                                                                                                                                 \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                     \
  {                                                                                                                                 \
    using Result = BOXPP_HTTP_RESULT_;                                                                                              \
    BOXPP_HTTP_RESULT_ handler(BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2));                                               \
  };                                                                                                                                \
  BOXPP_HTTP_REGISTER_(BOXPP_HTTP_VALIDATE_##k1(m1) BOXPP_HTTP_VALIDATE_##k2(m2), (BOXPP_PASS_##k1, BOXPP_PASS_##k2))               \
  }                                                                                                                                 \
  BOXPP_HTTP_RESULT_ BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2))

#define BOXPP_HTTP_3(ServiceType, m1, k1, m2, k2, m3, k3)                                                                           \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                 \
  namespace                                                                                                                         \
  {                                                                                                                                 \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                     \
  {                                                                                                                                 \
    using Result = BOXPP_HTTP_RESULT_;                                                                                              \
    BOXPP_HTTP_RESULT_ handler(BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2), BOXPP_HTTP_PARAM_(m3, k3));                    \
  };                                                                                                                                \
  BOXPP_HTTP_REGISTER_(BOXPP_HTTP_VALIDATE_##k1(m1) BOXPP_HTTP_VALIDATE_##k2(m2) BOXPP_HTTP_VALIDATE_##k3(m3),                     \
                       (BOXPP_PASS_##k1, BOXPP_PASS_##k2, BOXPP_PASS_##k3))                                                         \
  }                                                                                                                                 \
  BOXPP_HTTP_RESULT_ BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2),            \
                                                                   BOXPP_HTTP_PARAM_(m3, k3))
// clang-format on

// BOXPP_HTTP(Service[, Model, kind]...) — up to three validated parameters.
#define BOXPP_HTTP_PICK_(_1, _2, _3, _4, _5, _6, _7, NAME, ...) NAME
#define BOXPP_HTTP(...)                                                                                                                                        \
  BOXPP_HTTP_PICK_(                                                                                                                                            \
    __VA_ARGS__, BOXPP_HTTP_3, BOXPP_HTTP_ARITY_ERROR_, BOXPP_HTTP_2, BOXPP_HTTP_ARITY_ERROR_, BOXPP_HTTP_1, BOXPP_HTTP_ARITY_ERROR_, BOXPP_HTTP_0)            \
  (__VA_ARGS__)
