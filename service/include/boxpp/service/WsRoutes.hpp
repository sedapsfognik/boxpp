#pragma once

// WsRoutes.hpp — WebSocket endpoint registration infrastructure.
//
// Mirrors RmqRoutes.hpp but for WebSocket connections.
// Each handler is registered for a URL path (e.g. "/rng.deal.deck").
// The path, response type, and MIME type are defined in a generated endpoint
// header via BOXPP_CURRENT_WS_ENDPOINT macros.
//
// Usage in a handler .cpp:
//   #include "generated/cpp/service/MyService/endpoints/WsMyEndpoint.hpp"
//   BOXPP_WS(MyService, MyModel, body)
//   {
//     return boxpp::WsResult<MyResponse>(std::make_shared<MyResponse>(...));
//   }

#include <boxpp/service/WsResult.hpp>
#include <boxpp/service/WsServer.hpp>
#include <boxpp/service/HttpRoutes.hpp>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <functional>
#include <string>
#include <vector>

// Per-category WebSocket logging flag helpers.
// Logging flags of one WebSocket server (its WsSettings).
template<typename SettingsPtr> inline bool boxpp_ws_log_request_enabled(const SettingsPtr& c)  { return c && c->log_request().value_or(false);  }
template<typename SettingsPtr> inline bool boxpp_ws_log_response_enabled(const SettingsPtr& c) { return c && c->log_response().value_or(false); }

// The WebSocket server an endpoint is served on — a resources.websocket name
// from the service spec, set by the generated endpoint header (`server:`).
#define BOXPP_WS_CURRENT_SERVER BOXPP_CONCAT(BOXPP_WS_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _SERVER))

// ---------------------------------------------------------------------------
// Body validation helper (same pattern as RMQ)
// ---------------------------------------------------------------------------

template<typename Model, typename Validator>
inline std::pair<std::shared_ptr<Model>, std::optional<std::string>>
boxpp_ws_parse_body(const std::string& message)
{
  auto [model, error] = Validator::template create<boxpp::NlohmannJsonReader>(message);
  if (error)
    return { nullptr, error };
  return { model, std::nullopt };
}

// ---------------------------------------------------------------------------
// Response send helper
// Serializes the WsResult model and sends it back to the originating
// WebSocket connection. No reply is sent on error.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_SEND_WS_RESPONSE(result, service, hdl, boxppWsHandlerMs_)                                                      \
  do                                                                                                                         \
  {                                                                                                                          \
    if (!(result).isError())                                                                                                 \
    {                                                                                                                        \
      using BoxppWsRespType_ = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_TYPE));      \
      using BoxppWsRespVal_  = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_VALIDATOR)); \
      std::string boxppWsMime_ = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_MIME));    \
      std::string boxppWsBody_ = boxpp_serialize_model<BoxppWsRespType_, BoxppWsRespVal_>(*(result).getModel(), boxppWsMime_); \
      boxppWsBody_ = boxpp_inject_debug_data(boxppWsBody_, (boxppWsHandlerMs_));                                             \
      if (boxpp_ws_log_response_enabled((service)->getWsSettings(BOXPP_WS_CURRENT_SERVER)))                                 \
        spdlog::info("[ws] response body={}", boxpp_body_preview(boxppWsBody_));                                            \
      (service)->getWsServer(BOXPP_WS_CURRENT_SERVER).send((hdl), boxppWsBody_);                                            \
    }                                                                                                                        \
  } while (0)
// clang-format on

// ---------------------------------------------------------------------------
// Per-service WS route type definitions and global registry
// ---------------------------------------------------------------------------

#define BOXPP_DEFINE_WS_ROUTE_TYPES(ServiceType, RegistryName)                                                              \
  using ServiceType##_WsHandlerFn =                                                                                         \
    std::function<void(ServiceType*, boxpp::WsServer::WsConnectionHdl, const std::string&)>;                               \
  struct ServiceType##_WsRouteDef                                                                                            \
  {                                                                                                                          \
    std::string                  path;                                                                                       \
    ServiceType##_WsHandlerFn    handler;                                                                                    \
    std::string                  server; /* resources.websocket name */                                                      \
  };                                                                                                                         \
  inline std::vector<ServiceType##_WsRouteDef>& RegistryName()                                                              \
  {                                                                                                                          \
    static std::vector<ServiceType##_WsRouteDef> routes;                                                                    \
    return routes;                                                                                                           \
  }                                                                                                                          \
  namespace                                                                                                                  \
  {                                                                                                                          \
  using WsHandlerFn = ServiceType##_WsHandlerFn;                                                                            \
  using WsRouteDef  = ServiceType##_WsRouteDef;                                                                             \
  }

// Set the service context for WS route registration (used in each handler .cpp)
#define BOXPP_WS_ROUTES_CONTEXT(ServiceType)                                                                                \
  BOXPP_DEFINE_WS_ROUTE_TYPES(ServiceType, ServiceType##WsRoutes)                                                          \
  namespace boxpp_ws_route_ctx                                                                                               \
  {                                                                                                                          \
  using CurrentService = ServiceType;                                                                                        \
  inline auto& currentRegistry()                                                                                             \
  {                                                                                                                          \
    return ServiceType##WsRoutes();                                                                                          \
  }                                                                                                                          \
  }

// ---------------------------------------------------------------------------
// BOXPP_BIND_REGISTERED_WS_ROUTES
// Call this inside setupWsRoutes() to register all handlers with WsServer.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_BIND_REGISTERED_WS_ROUTES(ServiceType)                                                                        \
  for (const auto& boxppWsRoute_ : ServiceType##WsRoutes())                                                                 \
  {                                                                                                                          \
    ServiceType* boxppWsSelf_ = this;                                                                                        \
    getWsServer(boxppWsRoute_.server).registerHandler(                                                                       \
      boxppWsRoute_.path,                                                                                                    \
      [boxppWsSelf_, boxppWsHandler_ = boxppWsRoute_.handler, boxppWsLabel_ = boxppWsRoute_.path,                            \
       boxppWsSettings_ = getWsSettings(boxppWsRoute_.server)](                                                              \
        boxpp::WsServer::WsConnectionHdl hdl, const std::string& msg)                                                       \
      {                                                                                                                      \
        boxpp_thread_request_uuid() = boxpp_generate_request_uuid();                                                         \
        boxpp::ScopedHandlerLog boxppHandlerLog_("ws", boxppWsLabel_);                                                       \
        if (boxpp_ws_log_request_enabled(boxppWsSettings_))                                                                  \
          spdlog::info("[ws] request  ip={} path={} request_uuid={} body={}", boxpp::WsServer::getRemoteIp(hdl), boxppWsLabel_, boxpp_thread_request_uuid(), boxpp_body_preview(msg)); \
        boxppWsHandler_(boxppWsSelf_, hdl, msg);                                                                             \
      });                                                                                                                    \
  }
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_WS_1 — Typed WS handler with 1 JSON body parameter
//
// Usage:
//   #include "generated/cpp/service/MyService/endpoints/WsMyEndpoint.hpp"
//   BOXPP_WS(MyService, MyModel, body)
//   {
//     return boxpp::WsResult<MyResponse>(std::make_shared<MyResponse>(...));
//   }
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_WS_1(ServiceType, ModelType, paramName)                                                                                         \
  BOXPP_WS_ROUTES_CONTEXT(ServiceType)                                                                                                        \
  namespace                                                                                                                                    \
  {                                                                                                                                            \
  struct BOXPP_CONCAT(WsRouteHelper_, __LINE__) : boxpp_ws_route_ctx::CurrentService                                                          \
  {                                                                                                                                            \
    boxpp::WsResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_TYPE))>                                   \
      handler(std::shared_ptr<ModelType> BOXPP_PASS_##paramName);                                                                             \
  };                                                                                                                                           \
  struct BOXPP_CONCAT(WsRouteReg_, __LINE__)                                                                                                   \
  {                                                                                                                                            \
    BOXPP_CONCAT(WsRouteReg_, __LINE__)()                                                                                                      \
    {                                                                                                                                          \
      boxpp_ws_route_ctx::currentRegistry().push_back(                                                                                        \
        { BOXPP_CONCAT(BOXPP_WS_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _PATH)),                                                   \
          [](boxpp_ws_route_ctx::CurrentService*          self,                                                                               \
             boxpp::WsServer::WsConnectionHdl             hdl,                                                                                \
             const std::string&                           message)                                                                            \
          {                                                                                                                                    \
            auto [BOXPP_PASS_##paramName, boxppBodyErr_] = boxpp_ws_parse_body<ModelType, ModelType##Validator>(message);                     \
            if (boxppBodyErr_)                                                                                                                 \
            {                                                                                                                                  \
              std::string boxppBodyErrMsg_ = *boxppBodyErr_;                                                                                   \
              while (!boxppBodyErrMsg_.empty() && (boxppBodyErrMsg_.back() == '\n' || boxppBodyErrMsg_.back() == '\r')) \
                boxppBodyErrMsg_.pop_back();                                                                                                   \
              spdlog::warn("[ws] body parse error on {}: {}", BOXPP_CONCAT(BOXPP_WS_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _PATH)), boxppBodyErrMsg_); \
              return;                                                                                                                          \
            }                                                                                                                          \
            auto boxpp_ws_t0_         = std::chrono::steady_clock::now();                                                                      \
            auto result                = reinterpret_cast<BOXPP_CONCAT(WsRouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##paramName);     \
            auto boxpp_ws_handler_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_ws_t0_).count();  \
            BOXPP_SEND_WS_RESPONSE(result, self, hdl, boxpp_ws_handler_ms_);                                                                  \
          },                                                                                                                                   \
          BOXPP_WS_CURRENT_SERVER });                                                                                                                                \
    }                                                                                                                                          \
  };                                                                                                                                           \
  static BOXPP_CONCAT(WsRouteReg_, __LINE__) BOXPP_CONCAT(wsRouteRegInstance_, __LINE__);                                                     \
  }                                                                                                                                            \
  boxpp::WsResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_TYPE))>                                    \
    BOXPP_CONCAT(WsRouteHelper_, __LINE__)::handler(std::shared_ptr<ModelType> BOXPP_PASS_##paramName)
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_WS — variadic public macro, dispatches by argument count.
//
//   BOXPP_WS(Service, ModelType, paramName) → BOXPP_WS_1 (body param)
// ---------------------------------------------------------------------------
#define BOXPP_WS_PICK(_1, _2, _3, NAME, ...) NAME
#define BOXPP_WS(...) BOXPP_WS_PICK(__VA_ARGS__, BOXPP_WS_1, BOXPP_WS_1, BOXPP_WS_0, BOXPP_WS_0)(__VA_ARGS__)
