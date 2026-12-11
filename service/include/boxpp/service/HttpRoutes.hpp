#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/adapters/pistache/pistache_form_data_reader.hpp>
#include <boxpp/adapters/pistache/pistache_header_reader.hpp>
#include <boxpp/adapters/pistache/url_params_reader.hpp>
#include <boxpp/service/ApiKeyAuthorization.hpp>
#include <boxpp/service/HttpResponse.hpp>
#include <boxpp/service/JwtAuthorization.hpp>
#include <boxpp/service/RouteCommon.hpp>
#include <pistache/router.h>
#include <settings/HttpSettings.hpp>
#include <spdlog/spdlog.h>

#include <string_view>
#include <type_traits>

// The non-template helpers below are defined once, in the service runtime
// (src/HttpRoutes.cpp, src/RouteCommon.cpp).

// The request's headers by lower-cased name (header names are case-insensitive)
std::map<std::string, std::string> boxpp_extract_headers(const Pistache::Rest::Request& req);

// Helper function to convert Pistache form data to map
std::map<std::string, std::string> boxpp_extract_form_data(const Pistache::Rest::Request& req);

// Extracts X-Request-Id from HTTP request headers (case-insensitive), or generates a fresh UUID.
std::string boxpp_extract_request_uuid(const Pistache::Rest::Request& req);

// Returns the client IP of an HTTP request (from X-Forwarded-For if present, else direct peer).
std::string boxpp_http_client_ip(const Pistache::Rest::Request& req);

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
void boxpp_log_http_request(bool enabled, std::string_view method, std::string_view path, const std::string& body, const std::string& clientIp = {});

void boxpp_log_http_response(bool enabled, std::int32_t httpCode, const std::string& body);

// The settings of the HTTP server handling the current request. A service may
// run several HTTP servers (resources.http), each with its own logging flags
// and keys; the route lambda bound to a server sets this before running the
// handler, which runs synchronously on that server's worker thread.
HttpSettings::CPtr& boxpp_thread_http_settings();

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

// HTTP method name for handler logging.
const char* boxpp_http_method_name(Pistache::Http::Method method);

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
//
// ProtoReader is a template parameter so that this header only names
// boxpp::ProtobufMessageReader: the endpoint header of a protobuf body includes
// <boxpp/adapters/protobuf/protobuf_reader.hpp>.
namespace boxpp
{
class ProtobufMessageReader;
} // namespace boxpp

template<bool IsProto, typename Model, typename Validator, typename ProtoType, typename ProtoReader = boxpp::ProtobufMessageReader>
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
    ProtoReader reader(protoMsg);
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
// One reader per element of a JSON list body; std::nullopt (400 sent) when the body is not a JSON list.
std::optional<std::vector<std::unique_ptr<boxpp::IDataReader>>> boxpp_read_json_list_body(const Pistache::Rest::Request& req,
                                                                                          Pistache::Http::ResponseWriter& res);

template<typename Model, typename Validator>
inline std::optional<std::vector<std::shared_ptr<Model>>> boxpp_parse_body_items(const Pistache::Rest::Request& req, Pistache::Http::ResponseWriter& res)
{
  const auto readers = boxpp_read_json_list_body(req, res);
  if (!readers)
  {
    return std::nullopt;
  }
  std::vector<std::shared_ptr<Model>> items;
  items.reserve(readers->size());
  for (std::uint64_t i = 0; i < readers->size(); ++i)
  {
    const auto [model, error] = Validator::template create<boxpp::IDataReader>(*(*readers)[i]);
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
                "`items` is a list body: the spec's body must be `json::array<Model>`");                                                                       \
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
// body (`json::array<Model>`), passed as a vector of models:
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

// [[maybe_unused]]: a handler may validate a parameter it doesn't read (headers that only must be there).
#define BOXPP_HTTP_PARAM_(model, kind) [[maybe_unused]] BOXPP_PARAM_TYPE_##kind(model) BOXPP_PASS_##kind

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
