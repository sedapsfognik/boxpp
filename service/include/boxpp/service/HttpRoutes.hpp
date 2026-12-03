#pragma once

#include <boxpp/service/ApiKeyAuthorization.hpp>
#include <boxpp/service/JwtAuthorization.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <random>
#include <thread>
#include <boxpp/boxpp.hpp>
#include <spdlog/spdlog.h>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>
#include <settings/HttpSettings.hpp>
#include <nlohmann/json.hpp>
#include <pistache/router.h>

#include <string_view>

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
    auto eqPos = pair.find('=');
    if (eqPos != std::string::npos)
    {
      std::string key   = pair.substr(0, eqPos);
      std::string value = pair.substr(eqPos + 1);
      formDataMap[key]  = value;
    }
  }
  return formDataMap;
}

// Helper function to serialize model using the correct writer based on MIME
// type
namespace boxpp_detail
{
inline void ensureNlohmannJsonWriterRegistered()
{
  static bool done = []()
  {
    try
    {
      boxpp::AdapterRegistry::instance().registerJsonWriter<nlohmann::json>("application/json",
                                                                            [](nlohmann::json& json)
                                                                            {
                                                                              return std::make_unique<boxpp::NlohmannJsonWriter>(json);
                                                                            });
    }
    catch (...)
    {
      // Already registered by the static registrar — nothing to do.
    }
    return true;
  }();
  (void)done;
}
} // namespace boxpp_detail

template<typename Model, typename Validator>
inline std::string boxpp_serialize_model(const Model& model, std::string_view mimeType)
{
  if (mimeType == "application/json")
  {
    boxpp_detail::ensureNlohmannJsonWriterRegistered();
    auto writeResult = Validator::template write<nlohmann::json>(model, mimeType);
    if (writeResult.error)
    {
      throw std::runtime_error("Serialization error: " + *writeResult.error);
    }
    return writeResult.data->dump();
  }
  // Fallback for protobuf or other MIME types
  auto writeResult = Validator::template write<std::string>(model, mimeType);
  if (writeResult.error)
  {
    throw std::runtime_error("Serialization error: " + *writeResult.error);
  }
  return *writeResult.data;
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
  static thread_local std::mt19937 rng([] {
    return static_cast<std::mt19937::result_type>(
      std::chrono::steady_clock::now().time_since_epoch().count() ^
      std::hash<std::thread::id>{}(std::this_thread::get_id()));
  }());
  std::uniform_int_distribution<uint32_t> dist;
  const auto a  = dist(rng);
  const auto b  = dist(rng);
  const auto c  = (dist(rng) & 0x0FFFu) | 0x4000u;  // version 4
  const auto d  = (dist(rng) & 0x3FFFu) | 0x8000u;  // variant 10xx
  const auto e1 = dist(rng);
  const auto e2 = dist(rng) & 0xFFFFu;
  char buf[37];
  std::snprintf(buf, sizeof(buf), "%08x-%04x-%04x-%04x-%04x%08x",
                a, b & 0xFFFFu, c, d, e2, e1);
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
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
    if (lower == "x-request-id" && !val.empty())
      return val;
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
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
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
    auto json          = nlohmann::json::parse(jsonStr);
    json["debug_data"] = { { "handler_fn_ms", static_cast<int64_t>(handler_fn_ms) }, { "thread_id", boxpp_thread_id_str() } };
    const auto& uuid   = boxpp_thread_request_uuid();
    if (!uuid.empty()) json["debug_data"]["request_uuid"] = uuid;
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
  nlohmann::json json;
  json["error"]      = error;
  json["debug_data"] = { { "handler_fn_ms", static_cast<int64_t>(handler_fn_ms) }, { "thread_id", boxpp_thread_id_str() } };
  const auto& uuid   = boxpp_thread_request_uuid();
  if (!uuid.empty()) json["debug_data"]["request_uuid"] = uuid;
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
// Bodies are previewed (non-printable bytes escaped as \xHH, capped at 8 KB).
// Headers are deliberately never logged to avoid leaking auth tokens.
// ---------------------------------------------------------------------------
inline std::string boxpp_body_preview(const std::string& body, std::string::size_type maxLen = 8192)
{
  std::string out;
  const std::string::size_type n = body.size() < maxLen ? body.size() : maxLen;
  out.reserve(n + 32);
  for (std::string::size_type i = 0; i < n; ++i)
  {
    const unsigned char c = static_cast<unsigned char>(body[i]);
    if (c == '\n' || c == '\t' || (c >= 0x20 && c < 0x7f))
    {
      out.push_back(static_cast<char>(c));
    }
    else
    {
      static const char hex[] = "0123456789abcdef";
      out.push_back('\\');
      out.push_back('x');
      out.push_back(hex[c >> 4]);
      out.push_back(hex[c & 0x0f]);
    }
  }
  if (body.size() > maxLen)
  {
    out += "...(";
    out += std::to_string(body.size());
    out += " bytes total)";
  }
  return out;
}

inline void boxpp_log_http_request(bool enabled, std::string_view method, std::string_view path, const std::string& body, const std::string& clientIp = {})
{
  if (!enabled)
    return;
  const auto& uuid = boxpp_thread_request_uuid();
  if (body.empty())
    spdlog::info("[http] request  {} {} ip={} request_uuid={}", method, path, clientIp, uuid);
  else
    spdlog::info("[http] request  {} {} ip={} request_uuid={} body={}", method, path, clientIp, uuid, boxpp_body_preview(body));
}

inline void boxpp_log_http_response(bool enabled, int httpCode, const std::string& body)
{
  if (!enabled)
    return;
  if (httpCode >= 500)
  {
    if (body.empty()) spdlog::error("[http] response {}", httpCode);
    else spdlog::error("[http] response {} body={}", httpCode, boxpp_body_preview(body));
  }
  else if (httpCode >= 400)
  {
    if (body.empty()) spdlog::warn("[http] response {}", httpCode);
    else spdlog::warn("[http] response {} body={}", httpCode, boxpp_body_preview(body));
  }
  else
  {
    if (body.empty()) spdlog::info("[http] response {} (empty body)", httpCode);
    else spdlog::info("[http] response {} body={}", httpCode, boxpp_body_preview(body));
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
template<typename Service> inline bool boxpp_http_log_request_enabled(const Service*) { const auto& c = boxpp_thread_http_settings(); return c && c->log_request().value_or(false); }
template<typename Service> inline bool boxpp_http_log_200_enabled(const Service*)     { const auto& c = boxpp_thread_http_settings(); return c && c->log_200().value_or(false);     }
template<typename Service> inline bool boxpp_http_log_400_enabled(const Service*)     { const auto& c = boxpp_thread_http_settings(); return c && c->log_400().value_or(false);     }
template<typename Service> inline bool boxpp_http_log_401_enabled(const Service*)     { const auto& c = boxpp_thread_http_settings(); return c && c->log_401().value_or(false);     }
template<typename Service> inline bool boxpp_http_log_404_enabled(const Service*)     { const auto& c = boxpp_thread_http_settings(); return c && c->log_404().value_or(false);     }
template<typename Service> inline bool boxpp_http_log_500_enabled(const Service*)     { const auto& c = boxpp_thread_http_settings(); return c && c->log_500().value_or(false);     }

// Selects the per-category enabled flag based on the HTTP status code.
template<typename Service>
inline bool boxpp_should_log_response(const Service* s, int code)
{
  if (code >= 500) return boxpp_http_log_500_enabled(s);
  if (code == 404) return boxpp_http_log_404_enabled(s);
  if (code == 401 || code == 403) return boxpp_http_log_401_enabled(s);
  if (code >= 400) return boxpp_http_log_400_enabled(s);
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
  ScopedHandlerLog(std::string_view /*category*/, std::string /*label*/) {}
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
    case Pistache::Http::Method::Get: return "GET";
    case Pistache::Http::Method::Post: return "POST";
    case Pistache::Http::Method::Put: return "PUT";
    case Pistache::Http::Method::Delete: return "DELETE";
    case Pistache::Http::Method::Patch: return "PATCH";
    default: return "HTTP";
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
inline Pistache::Rest::Route::Result
boxpp_handle_not_found(const Service* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)
{
  const char* method = boxpp_http_method_name(req.method());
  if (boxpp_http_log_404_enabled(self)) spdlog::warn("[http] no matching route: {} {} -> 404", method, req.resource());
  boxpp_log_http_request(boxpp_http_log_request_enabled(self), method, req.resource(), req.body(), boxpp_http_client_ip(req));
  const std::string body = "{\"error\":\"Not Found\"}";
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
  auto headerMap   = boxpp_extract_headers(req);                                                                                                               \
  auto headerError = headers.validate(boxpp::PistacheHeaderReader(headerMap));                                                                                 \
  if (headerError)                                                                                                                                             \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self)) spdlog::warn("[http] 400 header validation: {}", *headerError);                                                     \
    res.send(Pistache::Http::Code::Bad_Request, std::string("Header validation error: ") + *headerError);                                                      \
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
      res.send(Pistache::Http::Code::Bad_Request, "Failed to parse protobuf request body");
      return nullptr;
    }
    boxpp::ProtobufMessageReader reader(protoMsg);
    auto [model, error] = Validator::create(reader);
    if (error)
    {
      spdlog::warn("[http] 400 body validation failed: {}", *error);
      res.send(Pistache::Http::Code::Bad_Request, std::string("Body validation error: ") + *error);
      return nullptr;
    }
    return model;
  }
  else
  {
    auto [model, error] = Validator::template create<boxpp::NlohmannJsonReader>(req.body());
    if (error)
    {
      spdlog::warn("[http] 400 body validation failed: {}", *error);
      res.send(Pistache::Http::Code::Bad_Request, std::string("Body validation error: ") + *error);
      return nullptr;
    }
    return model;
  }
}

#define BOXPP_VALIDATE_body(Model, req, res)                                                                                                                   \
  std::shared_ptr<Model> body;                                                                                                                                 \
  do                                                                                                                                                           \
  {                                                                                                                                                            \
    using ProtoType_ = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _REQUEST_PROTO));                                                    \
    constexpr bool isProto_ =                                                                                                                                  \
      std::string_view(BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _REQUEST_MIME))) == std::string_view("application/x-protobuf");      \
    body = boxpp_parse_body<isProto_, Model, Model##Validator, ProtoType_>(req, res);                                                                          \
    if (!body)                                                                                                                                                 \
    {                                                                                                                                                          \
      return;                                                                                                                                                  \
    }                                                                                                                                                          \
  } while (0)

#define BOXPP_VALIDATE_multipart(Model, req, res)                                                                                                              \
  auto formDataMap = boxpp_extract_form_data(req);                                                                                                             \
  boxpp::PistacheFormDataReader multipartReader_(formDataMap);                                                                                                 \
  auto [multipart, multipartError_] = Model##Validator::create(multipartReader_);                                                                              \
  if (multipartError_)                                                                                                                                         \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self)) spdlog::warn("[http] 400 multipart validation: {}", *multipartError_);                                              \
    res.send(Pistache::Http::Code::Bad_Request, std::string("Multipart validation error: ") + *multipartError_);                                               \
    return;                                                                                                                                                    \
  }

#define BOXPP_VALIDATE_query(Model, req, res)                                                                                                                  \
  boxpp::UrlParamsReader queryReader_(req.query().as_str());                                                                                                   \
  auto [query, queryError_] = Model##Validator::create(queryReader_);                                                                                          \
  if (queryError_)                                                                                                                                             \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self)) spdlog::warn("[http] 400 query validation: {}", *queryError_);                                                      \
    res.send(Pistache::Http::Code::Bad_Request, std::string("Query validation error: ") + *queryError_);                                                       \
    return;                                                                                                                                                    \
  }

#define BOXPP_VALIDATE_pathParams(Model, req, res, pathPattern)                                                                                                \
  std::string actualPath_  = req.resource();                                                                                                                   \
  std::string queryString_ = req.query().as_str();                                                                                                             \
  boxpp::UrlParamsReader pathParamsReader_(pathPattern, actualPath_, queryString_);                                                                            \
  auto [pathParams, pathParamsError_] = Model##Validator::create(pathParamsReader_);                                                                           \
  if (pathParamsError_)                                                                                                                                        \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self)) spdlog::warn("[http] 400 path param validation: {}", *pathParamsError_);                                            \
    res.send(Pistache::Http::Code::Bad_Request, std::string("Path parameter validation error: ") + *pathParamsError_);                                         \
    return;                                                                                                                                                    \
  }

// Query validation with path pattern - validates both path params and query
// string as one model
#define BOXPP_VALIDATE_query_with_path(Model, req, res, pathPattern)                                                                                           \
  std::string actualPath_  = req.resource();                                                                                                                   \
  std::string queryString_ = req.query().as_str();                                                                                                             \
  boxpp::UrlParamsReader queryReader_(pathPattern, actualPath_, queryString_);                                                                                 \
  auto [query, queryError_] = Model##Validator::create(queryReader_);                                                                                          \
  if (queryError_)                                                                                                                                             \
  {                                                                                                                                                            \
    if (boxpp_http_log_400_enabled(self)) spdlog::warn("[http] 400 query validation: {}", *queryError_);                                                      \
    res.send(Pistache::Http::Code::Bad_Request, std::string("Query validation error: ") + *queryError_);                                                       \
    return;                                                                                                                                                    \
  }

// Handler argument passers
#define BOXPP_PASS_headers headers
#define BOXPP_PASS_body body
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
    const char* server = ""; /* resources.http name; "" = the only server */                                                                                    \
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
  const std::string boxppHttpServer_ = (serverName);                                                                                                           \
  const HttpSettings::CPtr boxppHttpSettings_ = getHttpSettings(boxppHttpServer_);                                                                             \
  const bool boxppHttpOnlyServer_ = getDeclaredResources().http.size() == 1;                                                                                   \
  for (const auto& route : ServiceType##Routes())                                                                                                              \
  {                                                                                                                                                            \
    if (route.server[0] == '\0' && !boxppHttpOnlyServer_)                                                                                                      \
    {                                                                                                                                                          \
      spdlog::warn("[http] {} {} names no server and the service has several; not bound to '{}'",                                                              \
                   boxpp_http_method_name(route.method), route.path, boxppHttpServer_);                                                                        \
      continue;                                                                                                                                                \
    }                                                                                                                                                          \
    if (route.server[0] != '\0' && boxppHttpServer_ != route.server)                                                                                           \
    {                                                                                                                                                          \
      continue;                                                                                                                                                \
    }                                                                                                                                                          \
    router.addRoute(                                                                                                                                           \
      route.method,                                                                                                                                            \
      route.path,                                                                                                                                              \
      [this, &route, boxppHttpSettings_](const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                               \
        -> Pistache::Rest::Route::Result                                                                                                                       \
      {                                                                                                                                                        \
        boxpp_thread_http_settings() = boxppHttpSettings_;                                                                                                     \
        boxpp_thread_request_uuid() = boxpp_extract_request_uuid(req);                                                                                        \
        boxpp::ScopedHandlerLog boxppHandlerLog_(                                                                                                              \
          "http", std::string(boxpp_http_method_name(route.method)) + " " + route.path);                                                                       \
        boxpp_log_http_request(boxpp_http_log_request_enabled(this), boxpp_http_method_name(route.method), route.path, req.body(), boxpp_http_client_ip(req));                            \
        try                                                                                                                                                    \
        {                                                                                                                                                      \
          route.handler(this, req, std::move(res));                                                                                                            \
        }                                                                                                                                                      \
        catch (const std::exception& e)                                                                                                                        \
        {                                                                                                                                                      \
          if (boxpp_http_log_500_enabled(this))                                                                                                                \
            spdlog::error("[http] uncaught exception in {} {} (raw handler, no response sent): {}",                                                                                       \
                          boxpp_http_method_name(route.method), route.path, e.what());                                                                         \
        }                                                                                                                                                      \
        catch (...)                                                                                                                                            \
        {                                                                                                                                                      \
          if (boxpp_http_log_500_enabled(this))                                                                                                                \
            spdlog::error("[http] unknown exception in {} {} (raw handler, no response sent)",                                                                                             \
                          boxpp_http_method_name(route.method), route.path);                                                                                   \
        }                                                                                                                                                      \
        return Pistache::Rest::Route::Result::Ok;                                                                                                              \
      });                                                                                                                                                      \
  }                                                                                                                                                            \
  router.addNotFoundHandler(                                                                                                                                   \
    [this, boxppHttpSettings_](const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                                         \
    {                                                                                                                                                          \
      boxpp_thread_http_settings() = boxppHttpSettings_;                                                                                                       \
      return boxpp_handle_not_found(this, req, std::move(res));                                                                                                \
    });                                                                                                                                                        \
  }

// Typed handlers: an exception thrown by the handler body becomes a 500
// HttpResult, sent through the normal response path while the route lambda
// still owns the ResponseWriter. The exception text is logged, never sent.
template<typename Service>
inline void boxpp_log_handler_exception(const Service* self, const Pistache::Rest::Request& req, const char* what)
{
  if (boxpp_http_log_500_enabled(self))
    spdlog::error("[http] 500 uncaught exception in {} {}: {}", boxpp_http_method_name(req.method()), req.resource(), what);
}

#define BOXPP_INVOKE_TYPED_HANDLER(call)                                                                                                                   \
  [&]() -> decltype(call)                                                                                                                                  \
  {                                                                                                                                                        \
    try                                                                                                                                                    \
    {                                                                                                                                                      \
      return call;                                                                                                                                         \
    }                                                                                                                                                      \
    catch (const std::exception& e)                                                                                                                        \
    {                                                                                                                                                      \
      boxpp_log_handler_exception(self, req, e.what());                                                                                                    \
    }                                                                                                                                                      \
    catch (...)                                                                                                                                            \
    {                                                                                                                                                      \
      boxpp_log_handler_exception(self, req, "unknown exception");                                                                                         \
    }                                                                                                                                                      \
    return decltype(call)(Pistache::Http::Code::Internal_Server_Error, std::string("Internal server error"));                                              \
  }()

// Helper macros for parameter types in handler signatures
#define BOXPP_PARAM_TYPE_headers(Model) const Model&
#define BOXPP_PARAM_TYPE_body(Model) std::shared_ptr<Model>
#define BOXPP_PARAM_TYPE_multipart(Model) std::shared_ptr<Model>
#define BOXPP_PARAM_TYPE_query(Model) std::shared_ptr<Model>
#define BOXPP_PARAM_TYPE_pathParams(Model) std::shared_ptr<Model>

// Helper macro: serialize response, inject debug_data timing, and send.
// Must be used inside a typed-macro lambda where BOXPP_CURRENT_ENDPOINT is defined.
#define BOXPP_SEND_TYPED_RESPONSE(result, res, handler_fn_ms)                                                                                                  \
  if (result.isError())                                                                                                                                        \
  {                                                                                                                                                            \
    std::string boxppErrBody_ = boxpp_make_error_response(*result.getError(), handler_fn_ms);                                                                  \
    boxpp_log_http_response(boxpp_should_log_response(self, static_cast<int>(result.getHttpCode())), static_cast<int>(result.getHttpCode()), boxppErrBody_);   \
    res.send(result.getHttpCode(), boxppErrBody_, Pistache::Http::Mime::MediaType::fromString("application/json"));                                                        \
  }                                                                                                                                                            \
  else                                                                                                                                                         \
  {                                                                                                                                                            \
    using ResponseValidator_ = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_VALIDATOR));                                       \
    std::string mimeType     = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_MIME));                                            \
    std::string responseBody = boxpp_serialize_model<std::decay_t<decltype(*result.getModel())>, ResponseValidator_>(*result.getModel(), mimeType);            \
    responseBody             = boxpp_inject_debug_data(responseBody, handler_fn_ms);                                                                           \
    boxpp_log_http_response(boxpp_http_log_200_enabled(self), static_cast<int>(result.getHttpCode()), responseBody);                                           \
    res.send(result.getHttpCode(), responseBody, Pistache::Http::Mime::MediaType::fromString(mimeType));                                                                   \
  }

// New inline-body style route macros for different HTTP methods
// These allow writing the handler body directly after the macro call
// Usage: BOXPP_GET(ServiceType, "/path", ResponseType, responseName) { body }
#define BOXPP_GET_0(ServiceType, path, responseType, responseName)                                                                                             \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                \
  {                                                                                                                                                            \
    void handler(responseType responseName);                                                                                                                   \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                     \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                        \
    {                                                                                                                                                          \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                 \
        { Pistache::Http::Method::Get,                                                                                                                         \
          path,                                                                                                                                                \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                    \
          {                                                                                                                                                    \
            reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler(std::move(res));                                                            \
          } });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                          \
  }                                                                                                                                                            \
  void BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(responseType responseName)

// Typed GET with no validation parameters - handler returns HttpResult.
// Usage: BOXPP_GET_T0(ServiceType, "/path") { return HttpResult<T>(...); }
#define BOXPP_GET_T0(ServiceType, path)                                                                                                                        \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                \
  {                                                                                                                                                            \
    boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> handler();                                      \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                     \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                        \
    {                                                                                                                                                          \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                 \
        { Pistache::Http::Method::Get,                                                                                                                         \
          path,                                                                                                                                                \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                    \
          {                                                                                                                                                    \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                                                 \
            auto boxpp_t0_         = std::chrono::steady_clock::now();                                                                                         \
            auto result            = BOXPP_INVOKE_TYPED_HANDLER(reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler());                                                 \
            auto boxpp_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_t0_).count();                          \
            BOXPP_SEND_TYPED_RESPONSE(result, res, boxpp_handler_ms_)                                                                                          \
          } });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                          \
  }                                                                                                                                                            \
  boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> BOXPP_CONCAT(RouteHelper_, __LINE__)::handler()

// Typed GET with 1 validation parameter.
// Usage: BOXPP_GET_T1(ServiceType, "/path", HeadersModel, headers) { ... }
#define BOXPP_GET_T1(ServiceType, path, model1, type1)                                                                                                         \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                \
  {                                                                                                                                                            \
    boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> handler(BOXPP_PARAM_TYPE_##type1(model1)        \
                                                                                                                         BOXPP_PASS_##type1);                  \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                     \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                        \
    {                                                                                                                                                          \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                 \
        { Pistache::Http::Method::Get,                                                                                                                         \
          path,                                                                                                                                                \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                    \
          {                                                                                                                                                    \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                                                 \
            BOXPP_VALIDATE_##type1(model1, req, res);                                                                                                          \
            auto boxpp_t0_         = std::chrono::steady_clock::now();                                                                                         \
            auto result            = BOXPP_INVOKE_TYPED_HANDLER(reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##type1));                               \
            auto boxpp_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_t0_).count();                          \
            BOXPP_SEND_TYPED_RESPONSE(result, res, boxpp_handler_ms_)                                                                                          \
          } });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                          \
  }                                                                                                                                                            \
  boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(    \
    BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1)

// Typed GET with 2 validation parameters.
// Usage: BOXPP_GET_T2(ServiceType, "/path", H, headers, Q, query) { ... }
#define BOXPP_GET_T2(ServiceType, path, model1, type1, model2, type2)                                                                                          \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                \
  {                                                                                                                                                            \
    boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))>                                                 \
      handler(BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1, BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2);                                       \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                     \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                        \
    {                                                                                                                                                          \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                 \
        { Pistache::Http::Method::Get,                                                                                                                         \
          path,                                                                                                                                                \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                    \
          {                                                                                                                                                    \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                                                 \
            BOXPP_VALIDATE_##type1(model1, req, res);                                                                                                          \
            BOXPP_VALIDATE_##type2(model2, req, res);                                                                                                          \
            auto boxpp_t0_         = std::chrono::steady_clock::now();                                                                                         \
            auto result            = BOXPP_INVOKE_TYPED_HANDLER(reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##type1, BOXPP_PASS_##type2));           \
            auto boxpp_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_t0_).count();                          \
            BOXPP_SEND_TYPED_RESPONSE(result, res, boxpp_handler_ms_)                                                                                          \
          } });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                          \
  }                                                                                                                                                            \
  boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(    \
    BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1, BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2)

#define BOXPP_POST_0(ServiceType, path)                                                                                                                        \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                \
  {                                                                                                                                                            \
    boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> handler();                                      \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                     \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                        \
    {                                                                                                                                                          \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                 \
        { Pistache::Http::Method::Post,                                                                                                                        \
          path,                                                                                                                                                \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                    \
          {                                                                                                                                                    \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                                                 \
            auto boxpp_t0_         = std::chrono::steady_clock::now();                                                                                         \
            auto result            = BOXPP_INVOKE_TYPED_HANDLER(reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler());                                                 \
            auto boxpp_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_t0_).count();                          \
            BOXPP_SEND_TYPED_RESPONSE(result, res, boxpp_handler_ms_)                                                                                          \
          } });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                          \
  }                                                                                                                                                            \
  boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> BOXPP_CONCAT(RouteHelper_, __LINE__)::handler()

#define BOXPP_POST_1(ServiceType, path, model1, type1)                                                                                                         \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                \
  {                                                                                                                                                            \
    boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> handler(BOXPP_PARAM_TYPE_##type1(model1)        \
                                                                                                                         BOXPP_PASS_##type1);                  \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                     \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                        \
    {                                                                                                                                                          \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                 \
        { Pistache::Http::Method::Post,                                                                                                                        \
          path,                                                                                                                                                \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                    \
          {                                                                                                                                                    \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                                                 \
            BOXPP_VALIDATE_##type1(model1, req, res);                                                                                                          \
            auto boxpp_t0_         = std::chrono::steady_clock::now();                                                                                         \
            auto result            = BOXPP_INVOKE_TYPED_HANDLER(reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##type1));                               \
            auto boxpp_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_t0_).count();                          \
            BOXPP_SEND_TYPED_RESPONSE(result, res, boxpp_handler_ms_)                                                                                          \
          } });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                          \
  }                                                                                                                                                            \
  boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(    \
    BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1)

#define BOXPP_POST_2(ServiceType, path, model1, type1, model2, type2)                                                                                          \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                \
  {                                                                                                                                                            \
    boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))>                                                 \
      handler(BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1, BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2);                                       \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                     \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                        \
    {                                                                                                                                                          \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                 \
        { Pistache::Http::Method::Post,                                                                                                                        \
          path,                                                                                                                                                \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                    \
          {                                                                                                                                                    \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                                                 \
            BOXPP_VALIDATE_##type1(model1, req, res);                                                                                                          \
            BOXPP_VALIDATE_##type2(model2, req, res);                                                                                                          \
            auto boxpp_t0_         = std::chrono::steady_clock::now();                                                                                         \
            auto result            = BOXPP_INVOKE_TYPED_HANDLER(reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##type1, BOXPP_PASS_##type2));           \
            auto boxpp_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_t0_).count();                          \
            BOXPP_SEND_TYPED_RESPONSE(result, res, boxpp_handler_ms_)                                                                                          \
          } });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                          \
  }                                                                                                                                                            \
  boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(    \
    BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1, BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2)

#define BOXPP_POST_3(ServiceType, path, model1, type1, model2, type2, model3, type3)                                                                             \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                              \
  namespace                                                                                                                                                      \
  {                                                                                                                                                              \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                  \
  {                                                                                                                                                              \
    boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))>                                                   \
      handler(BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1,                                                                                               \
              BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2,                                                                                               \
              BOXPP_PARAM_TYPE_##type3(model3) BOXPP_PASS_##type3);                                                                                              \
  };                                                                                                                                                             \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                       \
  {                                                                                                                                                              \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                          \
    {                                                                                                                                                            \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                   \
        { Pistache::Http::Method::Post,                                                                                                                          \
          path,                                                                                                                                                  \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                      \
          {                                                                                                                                                      \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                                                   \
            BOXPP_VALIDATE_##type1(model1, req, res);                                                                                                            \
            BOXPP_VALIDATE_##type2(model2, req, res);                                                                                                            \
            BOXPP_VALIDATE_##type3(model3, req, res);                                                                                                            \
            auto boxpp_t0_ = std::chrono::steady_clock::now();                                                                                                   \
            auto result    = BOXPP_INVOKE_TYPED_HANDLER(reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##type1, BOXPP_PASS_##type2, BOXPP_PASS_##type3)); \
            auto boxpp_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_t0_).count();                            \
            BOXPP_SEND_TYPED_RESPONSE(result, res, boxpp_handler_ms_)                                                                                            \
          } });                                                                                                                                                  \
    }                                                                                                                                                            \
  };                                                                                                                                                             \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                            \
  }                                                                                                                                                              \
  boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(      \
    BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1,                                                                                                         \
    BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2,                                                                                                         \
    BOXPP_PARAM_TYPE_##type3(model3) BOXPP_PASS_##type3)

// POST with 2 validation parameters and a raw ResponseWriter (no typed response).
// Used for endpoints whose YAML response is just a description (no typed model).
// Usage: BOXPP_POST_RAW_2(ServiceType, path, H, headers, B, body,
// Pistache::Http::ResponseWriter, response)
#define BOXPP_POST_RAW_2(ServiceType, path, model1, type1, model2, type2, responseType, responseName)                                                          \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                \
  {                                                                                                                                                            \
    void handler(BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1, BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2, responseType responseName);         \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                     \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                        \
    {                                                                                                                                                          \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                 \
        { Pistache::Http::Method::Post,                                                                                                                        \
          path,                                                                                                                                                \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                    \
          {                                                                                                                                                    \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                                                 \
            BOXPP_VALIDATE_##type1(model1, req, res);                                                                                                          \
            BOXPP_VALIDATE_##type2(model2, req, res);                                                                                                          \
            reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##type1, BOXPP_PASS_##type2, std::move(res));                    \
          } });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                          \
  }                                                                                                                                                            \
  void BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(                                                                                                          \
    BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1, BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2, responseType responseName)

// ─────────────────────────────────────────────────────────────────────────────
// Public API: BOXPP_GET and BOXPP_POST
// These are the ONLY macros that endpoint .cpp files should call.
// Internal implementation macros (BOXPP_GET_IMPL4_*, BOXPP_POST_IMPL8_*, etc.)
// must not be used in endpoint files directly.
//
// BOXPP_GET — dispatches by argument count:
//   BOXPP_GET(ServiceType, "/path")
//       → typed handler, no params — returns HttpResult<ResponseType>
//   BOXPP_GET(ServiceType, "/path", Model, type)
//       → 'response' as type : raw ResponseWriter (void return, no auth check)
//       → other type token   : typed handler with 1 validated param
//   BOXPP_GET(ServiceType, "/path", M1, type1, M2, type2)
//       → typed handler with 2 validated params
//
// BOXPP_POST — dispatches by argument count:
//   BOXPP_POST(ServiceType, "/path")
//       → typed handler, no params
//   BOXPP_POST(ServiceType, "/path", Model, type)
//       → typed handler with 1 validated param
//   BOXPP_POST(ServiceType, "/path", M1, t1, M2, t2)
//       → typed handler with 2 validated params
//   BOXPP_POST(ServiceType, "/path", M1, t1, M2, t2, M3, t3)
//       → 'response' as t3 : raw handler — 2 validated params + ResponseWriter
//       → other t3 token   : typed handler with 3 validated params
//
// Valid type tokens: body | headers | query | multipart | pathParams | response
// ─────────────────────────────────────────────────────────────────────────────

// Arg-count selector — maps the number of variadic args to the correct impl macro.
#define BOXPP_GET_INLINE_MACRO(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, NAME, ...) NAME

// ─── 4-arg BOXPP_GET internal dispatcher ─────────────────────────────────────
// Reads the 3rd argument (parameter type token) and selects the implementation:
//   'response'            → BOXPP_GET_0   (raw void handler, ResponseWriter param)
//   headers/body/query/… → BOXPP_GET_T1  (typed HttpResult handler, 1 param)
#define BOXPP_GET_DISPATCH_4(ServiceType, path, model1, type1) BOXPP_CONCAT(BOXPP_GET_IMPL4_, type1)(ServiceType, path, model1, type1)

#define BOXPP_GET_IMPL4_response BOXPP_GET_0
#define BOXPP_GET_IMPL4_headers BOXPP_GET_T1
#define BOXPP_GET_IMPL4_body BOXPP_GET_T1
#define BOXPP_GET_IMPL4_query BOXPP_GET_T1
#define BOXPP_GET_IMPL4_multipart BOXPP_GET_T1
#define BOXPP_GET_IMPL4_pathParams BOXPP_GET_T1

// ─── 8-arg BOXPP_POST internal dispatcher ────────────────────────────────────
// Reads the 7th argument (3rd parameter type token) and selects the impl:
//   'response'            → BOXPP_POST_RAW_2  (raw void handler: 2 params + ResponseWriter)
//   headers/body/query/… → BOXPP_POST_3       (typed HttpResult handler, 3 params)
#define BOXPP_POST_DISPATCH_8(ServiceType, path, model1, type1, model2, type2, model3, type3)                                                                  \
  BOXPP_CONCAT(BOXPP_POST_IMPL8_, type3)                                                                                                                       \
  (ServiceType, path, model1, type1, model2, type2, model3, type3)

#define BOXPP_POST_IMPL8_response BOXPP_POST_RAW_2
#define BOXPP_POST_IMPL8_headers BOXPP_POST_3
#define BOXPP_POST_IMPL8_body BOXPP_POST_3
#define BOXPP_POST_IMPL8_query BOXPP_POST_3
#define BOXPP_POST_IMPL8_multipart BOXPP_POST_3
#define BOXPP_POST_IMPL8_pathParams BOXPP_POST_3

// ─── BOXPP_POST public macro ─────────────────────────────────────────────────
#define BOXPP_POST(...)                                                                                                                                        \
  BOXPP_GET_INLINE_MACRO(__VA_ARGS__,                                                                                                                          \
                         BOXPP_POST_3,          /* 10 args                              */                                                                     \
                         BOXPP_POST_3,          /*  9 args – shouldn't occur            */                                                                     \
                         BOXPP_POST_DISPATCH_8, /*  8 args – dispatch by 7th arg        */                                                                     \
                         BOXPP_POST_2,          /*  7 args – shouldn't occur            */                                                                     \
                         BOXPP_POST_2,          /*  6 args                              */                                                                     \
                         BOXPP_POST_1,          /*  5 args – shouldn't occur            */                                                                     \
                         BOXPP_POST_1,          /*  4 args                              */                                                                     \
                         BOXPP_POST_0,          /*  3 args – shouldn't occur            */                                                                     \
                         BOXPP_POST_0,          /*  2 args                              */                                                                     \
                         BOXPP_POST_0)          /* padding                              */                                                                     \
  (__VA_ARGS__)

// ─── BOXPP_GET public macro ──────────────────────────────────────────────────
#define BOXPP_GET(...)                                                                                                                                         \
  BOXPP_GET_INLINE_MACRO(__VA_ARGS__,                                                                                                                          \
                         BOXPP_GET_0,          /* 10 args                              */                                                                      \
                         BOXPP_GET_0,          /*  9 args                              */                                                                      \
                         BOXPP_GET_0,          /*  8 args                              */                                                                      \
                         BOXPP_GET_0,          /*  7 args                              */                                                                      \
                         BOXPP_GET_T2,         /*  6 args – typed, 2 params            */                                                                      \
                         BOXPP_GET_0,          /*  5 args                              */                                                                      \
                         BOXPP_GET_DISPATCH_4, /*  4 args – dispatch by 3rd arg        */                                                                      \
                         BOXPP_GET_0,          /*  3 args                              */                                                                      \
                         BOXPP_GET_T0,         /*  2 args – typed, no params           */                                                                      \
                         BOXPP_GET_T0)         /* padding                              */                                                                      \
  (__VA_ARGS__)

// ─── BOXPP_GET_WITH_PATH ───────────────────────────────────────────────────
// GET route with path parameters embedded in the URL (Pistache ":param" syntax).
// Internally converts ":param" to "{param}" for boxpp's UrlParamsReader.
// The second validation parameter receives both path params AND query string.
//
// Usage:
//   BOXPP_GET_WITH_PATH(ServiceType, "/balance/:playerId",
//                       HeadersModel, headers,
//                       QueryModel,   query) { ... }

// GET with path parameters and headers
// Usage: BOXPP_GET_WITH_PATH(ServiceType, "/balance/:playerId",
//                            HeadersModel, headers,
//                            QueryModel, query) { ... }
// Note: Use Pistache syntax ":paramName" for path pattern
// The pathPattern will be converted to boxpp syntax "{paramName}" internally
// for parsing The query model receives both path parameters AND query string
// parameters together
#define BOXPP_GET_WITH_PATH(ServiceType, path, model1, type1, model2, type2)                                                                                   \
  BOXPP_ROUTES_CONTEXT(ServiceType)                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  /* Convert :param to {param} for UrlParamsReader */                                                                                                          \
  inline std::string boxpp_convert_path_pattern_##__LINE__(const char* pistachePath)                                                                           \
  {                                                                                                                                                            \
    std::string result(pistachePath);                                                                                                                          \
    size_t pos = 0;                                                                                                                                            \
    while ((pos = result.find(':', pos)) != std::string::npos)                                                                                                 \
    {                                                                                                                                                          \
      size_t end = pos + 1;                                                                                                                                    \
      while (end < result.size() && (std::isalnum(result[end]) || result[end] == '_'))                                                                         \
        ++end;                                                                                                                                                 \
      std::string paramName = result.substr(pos + 1, end - pos - 1);                                                                                           \
      result.replace(pos, end - pos, "{" + paramName + "}");                                                                                                   \
      pos += paramName.size() + 2;                                                                                                                             \
    }                                                                                                                                                          \
    return result;                                                                                                                                             \
  }                                                                                                                                                            \
  struct BOXPP_CONCAT(RouteHelper_, __LINE__) : boxpp_route_ctx::CurrentService                                                                                \
  {                                                                                                                                                            \
    boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))>                                                 \
      handler(BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1, BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2);                                       \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RouteReg_, __LINE__)                                                                                                                     \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RouteReg_, __LINE__)()                                                                                                                        \
    {                                                                                                                                                          \
      boxpp_route_ctx::addRoute(BOXPP_HTTP_CURRENT_SERVER,                                                                                 \
        { Pistache::Http::Method::Get,                                                                                                                         \
          path,                                                                                                                                                \
          [](boxpp_route_ctx::CurrentService* self, const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter res)                                    \
          {                                                                                                                                                    \
            BOXPP_ENDPOINT_AUTH_CHECK(BOXPP_CURRENT_ENDPOINT)(req, res, self);                                                                                 \
            BOXPP_VALIDATE_##type1(model1, req, res);                                                                                                          \
            /* Query validation with path pattern - extracts path params +                                                                                     \
             * query params */                                                                                                                                 \
            std::string boxppPathPattern_ = boxpp_convert_path_pattern_##__LINE__(path);                                                                       \
            BOXPP_VALIDATE_##type2##_with_path(model2, req, res, boxppPathPattern_);                                                                           \
            auto boxpp_t0_         = std::chrono::steady_clock::now();                                                                                         \
            auto result            = BOXPP_INVOKE_TYPED_HANDLER(reinterpret_cast<BOXPP_CONCAT(RouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##type1, BOXPP_PASS_##type2));           \
            auto boxpp_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_t0_).count();                          \
            BOXPP_SEND_TYPED_RESPONSE(result, res, boxpp_handler_ms_)                                                                                          \
          } });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RouteReg_, __LINE__) BOXPP_CONCAT(routeRegInstance_, __LINE__);                                                                          \
  }                                                                                                                                                            \
  boxpp::HttpResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))> BOXPP_CONCAT(RouteHelper_, __LINE__)::handler(    \
    BOXPP_PARAM_TYPE_##type1(model1) BOXPP_PASS_##type1, BOXPP_PARAM_TYPE_##type2(model2) BOXPP_PASS_##type2)
