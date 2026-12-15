#pragma once

// BOXPP_WS — the handler of one WebSocket message type.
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
// and the message's model spec its type id: the `const:` it gives its family's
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
//   #include "MyService.hpp"
//   BOXPP_WS(MyService, MyService& service, JoinTable body)   // `body`: the validated JoinTable
//   {
//     return Result::of(service.joinTable(*body));             // Result: boxpp::WsResult<JoinTableResult>
//   }
//
// The body runs with the message's data already validated as the model; the
// result is sent back with the message's type_id and id, an error result (or a
// failure: WsResult::of, ::failed) as an error reply. Data that does not validate is
// answered with a 400 error reply (boxpp::callWsHandler, WsHandlerCall.hpp).

#include <cstdint>
#include <memory>
#include <utility>

#include <boxpp/service/RouteMacros.hpp>
#include <boxpp/service/RouteRegistry.hpp>
#include <boxpp/service/ws/WsHandlerCall.hpp>
#include <boxpp/service/ws/WsMessage.hpp>
#include <boxpp/service/ws/WsResult.hpp>
#include <boxpp/service/ws/WsRoute.hpp>
#include <boxpp/service/ws/WsServer.hpp>

// What the generated endpoint header defines for the current message type.
#define BOXPP_WS_CURRENT(suffix) BOXPP_CONCAT(BOXPP_WS_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, suffix))
#define BOXPP_WS_CURRENT_SERVER BOXPP_WS_CURRENT(_SERVER)   // resources.websocket name
#define BOXPP_WS_CURRENT_PATH BOXPP_WS_CURRENT(_PATH)       // the server's path, "/public"
#define BOXPP_WS_CURRENT_TYPE_ID BOXPP_WS_CURRENT(_TYPE_ID) // the envelope's type_id
#define BOXPP_WS_CURRENT_LABEL BOXPP_WS_CURRENT(_LABEL)     // "public/JoinTable", for logs
#define BOXPP_WS_CURRENT_RESPONSE_TYPE BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_TYPE))
#define BOXPP_WS_CURRENT_RESPONSE_VALIDATOR BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_WS_ENDPOINT, _RESPONSE_VALIDATOR))

// The handler on the current line: a plain, file-local function named after the line
// (HttpRouteMacros.hpp says why `static`).
#define BOXPP_WS_HANDLER_ BOXPP_CONCAT(wsHandler_, __LINE__)

// BOXPP_WS(Service, Service& service, Model body) expands to, in order:
//   1. the check of the service parameter (RouteMacros.hpp, BOXPP_CHECK_SERVICE_) and of the
//      message's kind, and `Result`, boxpp::WsResult<Response>, which the handler body answers with;
//   2. the declaration of the handler,
//      `static Result wsHandler_<line>(Service& service, std::shared_ptr<Model> body)`;
//   3. a constant whose initialiser registers the message type for the generated base of Service
//      (boxpp::registerRoute<Service::GeneratedBase>): its server, path, type_id and label from the
//      endpoint header, and a route function that runs the handler on the service cast to Service
//      through boxpp::callWsHandler;
//   4. the start of the handler's definition: the braces after the macro are its body.
// The kinds a WebSocket handler takes: its message, `body`.
#define BOXPP_WS_TAKES_body true

#define BOXPP_WS_PAIR_(ServiceType, ServiceParameter, serviceKind, ModelType, paramName)                                                                       \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  BOXPP_CHECK_SERVICE_(ServiceType, ServiceParameter, serviceKind)                                                                                             \
  static_assert(BOXPP_WS_TAKES_##paramName, "a WebSocket handler takes its message as `body`: BOXPP_WS(Service, Service& service, Model body)");               \
  using Result = boxpp::WsResult<BOXPP_WS_CURRENT_RESPONSE_TYPE>; /* the handler body answers Result::of(…) */                                                 \
  }                                                                                                                                                            \
  static boxpp::WsResult<BOXPP_WS_CURRENT_RESPONSE_TYPE> BOXPP_WS_HANDLER_([[maybe_unused]] ServiceType& service,                                              \
                                                                           [[maybe_unused]] std::shared_ptr<ModelType> BOXPP_PASS_##paramName);                \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  [[maybe_unused]] const bool BOXPP_CONCAT(wsRouteRegistered_, __LINE__) = boxpp::registerRoute<ServiceType::GeneratedBase>(boxpp::WsRoute{                    \
    .server = BOXPP_WS_CURRENT_SERVER,                                                                                                                         \
    .path   = BOXPP_WS_CURRENT_PATH,                                                                                                                           \
    .typeId = static_cast<std::uint32_t>(BOXPP_WS_CURRENT_TYPE_ID),                                                                                            \
    .label  = BOXPP_WS_CURRENT_LABEL,                                                                                                                          \
    .handler =                                                                                                                                                 \
      [](boxpp::BaseService& service, const boxpp::WsRoute& route, const boxpp::WsServer::Connection connection, const boxpp::WsMessage& message)              \
    {                                                                                                                                                          \
      boxpp::callWsHandler<ModelType, ModelType##Validator, BOXPP_WS_CURRENT_RESPONSE_TYPE, BOXPP_WS_CURRENT_RESPONSE_VALIDATOR>(                              \
        service,                                                                                                                                               \
        route,                                                                                                                                                 \
        connection,                                                                                                                                            \
        message,                                                                                                                                               \
        [&service](std::shared_ptr<ModelType> model)                                                                                                           \
        {                                                                                                                                                      \
          return BOXPP_WS_HANDLER_(static_cast<ServiceType&>(service), std::move(model));                                                                      \
        });                                                                                                                                                    \
    },                                                                                                                                                         \
  });                                                                                                                                                          \
  }                                                                                                                                                            \
  boxpp::WsResult<BOXPP_WS_CURRENT_RESPONSE_TYPE> BOXPP_WS_HANDLER_([[maybe_unused]] ServiceType& service,                                                     \
                                                                    [[maybe_unused]] std::shared_ptr<ModelType> BOXPP_PASS_##paramName)

// BOXPP_WS(Service, Service& service, Model body): each parameter split into its type and its kind
// (RouteMacros.hpp).
#define BOXPP_WS(ServiceType, serviceParameter, parameter) BOXPP_CALL_(BOXPP_WS_PAIR_, (ServiceType, BOXPP_SPLIT_(serviceParameter), BOXPP_SPLIT_(parameter)))
