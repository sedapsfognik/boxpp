#pragma once

// WsRoutes.hpp — WebSocket message handler registration.
//
// The service spec declares, per WebSocket server, the message types it handles:
//
//   resources:
//     websocket: [public]          # clients connect to ws://host:port/public
//
//   ws/public/JoinTable:           # ws/<server>/<Model>
//     operationId: handleJoinTable
//     response: json::JoinTableResult
//
// and the message's model spec its type id — the `const:` it gives its family's
// `unique: override` field (one server takes the messages of one family):
//
//   name: TableMessage             # spec/models/requests/TableMessage.yaml
//   type: object
//   properties:
//     type_id: {type: u32, unique: override}
//
//   name: JoinTable                # spec/models/requests/JoinTable.yaml
//   type: TableMessage
//   properties:
//     type_id: {const: 3}          # the envelope's type_id (WsEnvelope.hpp)
//     seat: {type: u8}
//
// The generated endpoint header (endpoints/WsPublicJoinTable.hpp) defines the
// server, its path, the type_id and the response type; the handler .cpp is:
//
//   #include "generated/cpp/service/MyService/endpoints/WsPublicJoinTable.hpp"
//   BOXPP_WS(MyService, JoinTable, body)        // `body`: the validated JoinTable
//   {
//     return boxpp::WsResult<JoinTableResult>(std::make_shared<JoinTableResult>(...));
//   }
//
// The body runs with the message's data already validated as the model; the
// result is sent back with the message's type_id and id, an error result as an
// error reply. Data that does not validate is answered with a 400 error reply.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/RouteCommon.hpp>
#include <boxpp/service/WsResult.hpp>
#include <boxpp/service/WsServer.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

// Logging flags of one WebSocket server (its WsSettings).
namespace boxpp
{
template<typename SettingsPtr>
inline bool wsLogRequestEnabled(const SettingsPtr& c) noexcept
{
  return c && c->log_request().value_or(false);
}

template<typename SettingsPtr>
inline bool wsLogResponseEnabled(const SettingsPtr& c) noexcept
{
  return c && c->log_response().value_or(false);
}
} // namespace boxpp

// What the generated endpoint header defines for the current message type.
#define BOXPP_WS_CURRENT(suffix) BOXPP_CONCAT(BOXPP_WS_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, suffix))
#define BOXPP_WS_CURRENT_SERVER BOXPP_WS_CURRENT(_SERVER)   // resources.websocket name
#define BOXPP_WS_CURRENT_PATH BOXPP_WS_CURRENT(_PATH)       // the server's path, "/public"
#define BOXPP_WS_CURRENT_TYPE_ID BOXPP_WS_CURRENT(_TYPE_ID) // the envelope's type_id
#define BOXPP_WS_CURRENT_LABEL BOXPP_WS_CURRENT(_LABEL)     // "public/JoinTable", for logs

// ---------------------------------------------------------------------------
// The message's data → the model
// ---------------------------------------------------------------------------

namespace boxpp
{
template<typename Model, typename Validator>
inline std::pair<std::shared_ptr<Model>, std::optional<std::string>> wsParseBody(const std::string& data) noexcept
{
  const auto [model, error] = Validator::template create<boxpp::NlohmannJsonReader>(data);
  if (error)
  {
    return {nullptr, error};
  }
  return {model, std::nullopt};
}
} // namespace boxpp

// ---------------------------------------------------------------------------
// The handler's result → the reply (data or error) to the message
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_SEND_WS_RESPONSE(result, service, hdl, message, boxppWsHandlerMs_)                                              \
  do                                                                                                                         \
  {                                                                                                                          \
    auto& boxppWsServer_ = (service)->getWsServer(BOXPP_WS_CURRENT_SERVER);                                                 \
    const bool boxppWsLogResponse_ = boxpp::wsLogResponseEnabled((service)->getWsSettings(BOXPP_WS_CURRENT_SERVER));     \
    if ((result).isError())                                                                                                  \
    {                                                                                                                        \
      if (boxppWsLogResponse_)                                                                                               \
        spdlog::info("[ws] {} error {}: {}", BOXPP_WS_CURRENT_LABEL, (result).getCode(), *(result).getError());             \
      boxppWsServer_.replyError((hdl), (message), (result).getCode(), *(result).getError());                                 \
    }                                                                                                                        \
    else                                                                                                                     \
    {                                                                                                                        \
      using BoxppWsRespType_ = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_TYPE));      \
      using BoxppWsRespVal_  = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_VALIDATOR)); \
      const std::string boxppWsMime_ = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_MIME)); \
      const auto boxppWsModel_ = (result).getModel();                                                                    \
      const auto boxppWsWritten_ = boxppWsModel_                                                                         \
        ? boxpp::serializeModel<BoxppWsRespType_, BoxppWsRespVal_>(*boxppWsModel_, boxppWsMime_)                         \
        : boxpp::WriteResult<std::string>{std::string("the handler returned no model"), std::nullopt, std::nullopt};     \
      if (!boxppWsWritten_.data)                                                                                         \
      {                                                                                                                  \
        spdlog::error("[ws] {} reply: {}", BOXPP_WS_CURRENT_LABEL, boxppWsWritten_.error.value_or("nothing written"));   \
        boxppWsServer_.replyError((hdl), (message), 500, "internal error");                                              \
      }                                                                                                                  \
      else                                                                                                               \
      {                                                                                                                  \
        const std::string boxppWsBody_ = boxpp::injectDebugData(*boxppWsWritten_.data, (boxppWsHandlerMs_));             \
        if (boxppWsLogResponse_)                                                                                         \
          spdlog::info("[ws] {} reply data={}", BOXPP_WS_CURRENT_LABEL, boxpp::bodyPreview(boxppWsBody_));               \
        boxppWsServer_.reply((hdl), (message), boxppWsBody_);                                                            \
      } \
    }                                                                                                                        \
  } while (0)
// clang-format on

// ---------------------------------------------------------------------------
// Per-service WS route types and registry
// ---------------------------------------------------------------------------

#define BOXPP_DEFINE_WS_ROUTE_TYPES(ServiceType, RegistryName)                                                                                                 \
  using ServiceType##_WsHandlerFn = std::function<void(ServiceType*, boxpp::WsServer::WsConnectionHdl, const boxpp::WsMessage&)>;                              \
  struct ServiceType##_WsRouteDef                                                                                                                              \
  {                                                                                                                                                            \
    std::string path; /* the server's path, "/public" */                                                                                                       \
    uint32_t typeId;  /* the envelope's type_id */                                                                                                             \
    ServiceType##_WsHandlerFn handler;                                                                                                                         \
    std::string server; /* resources.websocket name */                                                                                                         \
    std::string label;  /* "public/JoinTable" */                                                                                                               \
  };                                                                                                                                                           \
  inline std::vector<ServiceType##_WsRouteDef>& RegistryName()                                                                                                 \
  {                                                                                                                                                            \
    static std::vector<ServiceType##_WsRouteDef> routes;                                                                                                       \
    return routes;                                                                                                                                             \
  }                                                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  using WsHandlerFn = ServiceType##_WsHandlerFn;                                                                                                               \
  using WsRouteDef  = ServiceType##_WsRouteDef;                                                                                                                \
  }

// Set the service context for WS route registration (used in each handler .cpp)
#define BOXPP_WS_ROUTES_CONTEXT(ServiceType)                                                                                                                   \
  BOXPP_DEFINE_WS_ROUTE_TYPES(ServiceType, ServiceType##WsRoutes)                                                                                              \
  namespace boxpp_ws_route_ctx                                                                                                                                 \
  {                                                                                                                                                            \
  using CurrentService = ServiceType;                                                                                                                          \
  inline auto& currentRegistry()                                                                                                                               \
  {                                                                                                                                                            \
    return ServiceType##WsRoutes();                                                                                                                            \
  }                                                                                                                                                            \
  }

// ---------------------------------------------------------------------------
// BOXPP_BIND_REGISTERED_WS_ROUTES — called by the generated setupWsRoutes():
// registers every message type with its WebSocket server.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_BIND_REGISTERED_WS_ROUTES(ServiceType)                                                                        \
  for (const auto& boxppWsRoute_ : ServiceType##WsRoutes())                                                                 \
  {                                                                                                                          \
    ServiceType* const boxppWsSelf_ = this;                                                                                  \
    getWsServer(boxppWsRoute_.server).registerHandler(                                                                       \
      boxppWsRoute_.path,                                                                                                    \
      boxppWsRoute_.typeId,                                                                                                  \
      [boxppWsSelf_, boxppWsHandler_ = boxppWsRoute_.handler, boxppWsLabel_ = boxppWsRoute_.label,                           \
       boxppWsSettings_ = getWsSettings(boxppWsRoute_.server)](                                                              \
        boxpp::WsServer::WsConnectionHdl hdl, const boxpp::WsMessage& message)                                              \
      {                                                                                                                      \
        boxpp::threadRequestUuid() = boxpp::generateRequestUuid();                                                         \
        boxpp::ScopedHandlerLog boxppHandlerLog_("ws", boxppWsLabel_);                                                       \
        if (boxpp::wsLogRequestEnabled(boxppWsSettings_))                                                                  \
          spdlog::info("[ws] request  ip={} {} type_id={} request_uuid={} data={}", boxpp::WsServer::getRemoteIp(hdl),      \
                       boxppWsLabel_, message.typeId, boxpp::threadRequestUuid(), boxpp::bodyPreview(message.data));        \
        boxppWsHandler_(boxppWsSelf_, hdl, message);                                                                         \
      });                                                                                                                    \
  }
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_WS — a message handler: the data is validated as ModelType before the
// body runs; the body returns a WsResult of the response model.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_WS_1(ServiceType, ModelType, paramName)                                                                                         \
  BOXPP_WS_ROUTES_CONTEXT(ServiceType)                                                                                                        \
  namespace                                                                                                                                    \
  {                                                                                                                                            \
  struct BOXPP_CONCAT(WsRouteHelper_, __LINE__) : boxpp_ws_route_ctx::CurrentService                                                          \
  {                                                                                                                                            \
    boxpp::WsResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_TYPE))>                                   \
      handler(std::shared_ptr<ModelType> BOXPP_PASS_##paramName);                                                                    \
  };                                                                                                                                           \
  struct BOXPP_CONCAT(WsRouteReg_, __LINE__)                                                                                                   \
  {                                                                                                                                            \
    BOXPP_CONCAT(WsRouteReg_, __LINE__)()                                                                                                      \
    {                                                                                                                                          \
      boxpp_ws_route_ctx::currentRegistry().push_back(                                                                                        \
        { BOXPP_WS_CURRENT_PATH,                                                                                                               \
          static_cast<uint32_t>(BOXPP_WS_CURRENT_TYPE_ID),                                                                                     \
          [](boxpp_ws_route_ctx::CurrentService* self, boxpp::WsServer::WsConnectionHdl hdl, const boxpp::WsMessage& message)                  \
          {                                                                                                                                    \
            const auto [BOXPP_PASS_##paramName, boxppBodyErr_] = boxpp::wsParseBody<ModelType, ModelType##Validator>(message.data);           \
            if (boxppBodyErr_)                                                                                                                 \
            {                                                                                                                                  \
              std::string boxppBodyErrMsg_ = *boxppBodyErr_;                                                                                   \
              while (boxpp::lastOf(boxppBodyErrMsg_) != nullptr && (*boxpp::lastOf(boxppBodyErrMsg_) == '\n' || *boxpp::lastOf(boxppBodyErrMsg_) == '\r'))                      \
                boxppBodyErrMsg_.pop_back();                                                                                                   \
              spdlog::warn("[ws] {} invalid data: {}", BOXPP_WS_CURRENT_LABEL, boxppBodyErrMsg_);                                             \
              self->getWsServer(BOXPP_WS_CURRENT_SERVER).replyError(hdl, message, 400, boxppBodyErrMsg_);                                     \
              return;                                                                                                                          \
            }                                                                                                                                  \
            const auto boxppWsT0_         = std::chrono::steady_clock::now();                                                                \
            const auto result = boxpp::guardHandler(                                                                                                   \
              "ws", BOXPP_WS_CURRENT_LABEL,                                                                                                            \
              [&] { return reinterpret_cast<BOXPP_CONCAT(WsRouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##paramName); }, /* safe: the empty route helper, see service-runtime.md */ \
              [](std::string) noexcept                                                                                                                 \
              {                                                                                                                                        \
                using Result = boxpp::WsResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_TYPE))>;                \
                return Result::makeError("internal error", 500); /* the exception text is logged, never sent */                                        \
              });                                                                                                                                      \
            const auto boxppWsHandlerMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxppWsT0_).count(); \
            BOXPP_SEND_WS_RESPONSE(result, self, hdl, message, boxppWsHandlerMs_);                                                         \
          },                                                                                                                                   \
          BOXPP_WS_CURRENT_SERVER,                                                                                                             \
          BOXPP_WS_CURRENT_LABEL });                                                                                                           \
    }                                                                                                                                          \
  };                                                                                                                                           \
  static BOXPP_CONCAT(WsRouteReg_, __LINE__) BOXPP_CONCAT(wsRouteRegInstance_, __LINE__);                                                     \
  }                                                                                                                                            \
  boxpp::WsResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_TYPE))>                                    \
    BOXPP_CONCAT(WsRouteHelper_, __LINE__)::handler(std::shared_ptr<ModelType> BOXPP_PASS_##paramName)
// clang-format on

// BOXPP_WS(Service, ModelType, paramName) — the public macro.
#define BOXPP_WS(...) BOXPP_WS_1(__VA_ARGS__)
