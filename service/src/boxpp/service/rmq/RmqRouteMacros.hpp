#pragma once

// BOXPP_RMQ — the handler of one message of a RabbitMQ queue.
//
// The service spec declares each queue with its bindings, and the messages it
// takes:
//
//   rmq/bus/demo_commands:                      # rmq/<connection>/<queue>
//     bindings:
//       - exchange: demo.events
//         routingKey: demo.commands.#
//
//   rmq/bus/demo_commands/StoreNote:            # rmq/<connection>/<queue>/<Model>
//     operationId: handleRmqStoreNote
//     response:                                 # optional
//       exchange: demo.events
//       routingKey: demo.events.note_stored
//       body: json::NoteStored
//
// A queue that takes several messages takes one family: a base model with a
// `unique: override` field (integer or string, any name) that each message
// fixes with `const:`. The body is the message's JSON; that field's value picks
// the handler (RmqDispatch.hpp).
//
// The handler .cpp:
//
//   #include "generated/cpp/service/MyService/endpoints/RmqDemoCommandsStoreNote.hpp"
//   #include "MyService.hpp"
//   BOXPP_RMQ(MyService, MyService& service, StoreNote body)   // body: the validated StoreNote
//   {
//     return Result::of(service.storeNote(*body));   // Result: boxpp::RmqResult<NoteStored>, published
//   }                                                 // on the response's exchange / routing key
//
// Without `response:` the handler returns boxpp::RmqAck::ok() / ::makeError() (Result is RmqAck).
// A failure (RmqResult::of, ::failed) is a retry when Unavailable or BadGateway, an error otherwise.
// A message that does not parse or validate, has no or an unknown family
// value, or whose handler returns an error is nacked (not requeued; makeRetry()
// requeues); otherwise it is acked after the response is published
// (boxpp::callRmqHandler, RmqHandlerCall.hpp).

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include <boxpp/service/RouteMacros.hpp>
#include <boxpp/service/RouteRegistry.hpp>
#include <boxpp/service/rmq/RmqAck.hpp>
#include <boxpp/service/rmq/RmqHandlerCall.hpp>
#include <boxpp/service/rmq/RmqResult.hpp>
#include <boxpp/service/rmq/RmqRoute.hpp>

// What the generated endpoint header says about the current endpoint.
#define BOXPP_RMQ_CURRENT(suffix) BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, suffix))
#define BOXPP_RMQ_CURRENT_CONNECTION BOXPP_RMQ_CURRENT(_CONNECTION)
#define BOXPP_RMQ_CURRENT_QUEUE BOXPP_RMQ_CURRENT(_QUEUE)
#define BOXPP_RMQ_CURRENT_DISCRIMINATOR BOXPP_RMQ_CURRENT(_DISCRIMINATOR)
#define BOXPP_RMQ_CURRENT_LABEL BOXPP_RMQ_CURRENT(_LABEL)
#define BOXPP_RMQ_CURRENT_RESPONSE_TYPE BOXPP_RMQ_CURRENT(_RESPONSE_TYPE)
#define BOXPP_RMQ_CURRENT_RESPONSE_VALIDATOR BOXPP_RMQ_CURRENT(_RESPONSE_VALIDATOR)
#define BOXPP_RMQ_CURRENT_RESPONSE_CONNECTION BOXPP_RMQ_CURRENT(_RESPONSE_CONNECTION)
#define BOXPP_RMQ_CURRENT_RESPONSE_EXCHANGE BOXPP_RMQ_CURRENT(_RESPONSE_EXCHANGE)
#define BOXPP_RMQ_CURRENT_RESPONSE_ROUTING_KEY BOXPP_RMQ_CURRENT(_RESPONSE_ROUTING_KEY)

// The handler on the current line: a plain, file-local function named after the line
// (HttpRouteMacros.hpp says why `static`).
#define BOXPP_RMQ_HANDLER_ BOXPP_CONCAT(rmqHandler_, __LINE__)

// BOXPP_RMQ(Service, Service& service, Model body) expands to, in order:
//   1. the check of the service parameter (RouteMacros.hpp, BOXPP_CHECK_SERVICE_) and of the
//      message's kind, and `Result`, boxpp::RmqResult<Response> (RmqResult<void>, that is RmqAck,
//      without a `response:`), which the handler body answers with;
//   2. the declaration of the handler,
//      `static Result rmqHandler_<line>(Service& service, std::shared_ptr<Model> body)`;
//   3. a constant whose initialiser registers the message for the generated base of Service
//      (boxpp::registerRoute<Service::GeneratedBase>): its connection, queue, family value, label
//      and response from the endpoint header, and a route function that runs the handler on the
//      service cast to Service through boxpp::callRmqHandler;
//   4. the start of the handler's definition: the braces after the macro are its body.
// The kinds a RabbitMQ handler takes: its message, `body`.
#define BOXPP_RMQ_TAKES_body true

#define BOXPP_RMQ_PAIR_(ServiceType, ServiceParameter, serviceKind, ModelType, paramName)                                                                      \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  BOXPP_CHECK_SERVICE_(ServiceType, ServiceParameter, serviceKind)                                                                                             \
  static_assert(BOXPP_RMQ_TAKES_##paramName, "a RabbitMQ handler takes its message as `body`: BOXPP_RMQ(Service, Service& service, Model body)");              \
  using Result = boxpp::RmqResult<BOXPP_RMQ_CURRENT_RESPONSE_TYPE>; /* the handler body answers Result::of(…) */                                               \
  }                                                                                                                                                            \
  static boxpp::RmqResult<BOXPP_RMQ_CURRENT_RESPONSE_TYPE> BOXPP_RMQ_HANDLER_([[maybe_unused]] ServiceType& service,                                           \
                                                                              [[maybe_unused]] std::shared_ptr<ModelType> BOXPP_PASS_##paramName);             \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  [[maybe_unused]] const bool BOXPP_CONCAT(rmqRouteRegistered_, __LINE__) = boxpp::registerRoute<ServiceType::GeneratedBase>(boxpp::RmqRoute{                  \
    .connection         = BOXPP_RMQ_CURRENT_CONNECTION,                                                                                                        \
    .queue              = BOXPP_RMQ_CURRENT_QUEUE,                                                                                                             \
    .discriminator      = BOXPP_RMQ_CURRENT_DISCRIMINATOR,                                                                                                     \
    .label              = BOXPP_RMQ_CURRENT_LABEL,                                                                                                             \
    .responseConnection = BOXPP_RMQ_CURRENT_RESPONSE_CONNECTION,                                                                                               \
    .responseExchange   = BOXPP_RMQ_CURRENT_RESPONSE_EXCHANGE,                                                                                                 \
    .responseRoutingKey = BOXPP_RMQ_CURRENT_RESPONSE_ROUTING_KEY,                                                                                              \
    .handler =                                                                                                                                                 \
      [](boxpp::BaseService& service, const boxpp::RmqRoute& route, const std::string& body, const std::uint64_t deliveryTag)                                  \
    {                                                                                                                                                          \
      boxpp::callRmqHandler<ModelType, ModelType##Validator, BOXPP_RMQ_CURRENT_RESPONSE_TYPE, BOXPP_RMQ_CURRENT_RESPONSE_VALIDATOR>(                           \
        service,                                                                                                                                               \
        route,                                                                                                                                                 \
        body,                                                                                                                                                  \
        deliveryTag,                                                                                                                                           \
        [&service](std::shared_ptr<ModelType> model)                                                                                                           \
        {                                                                                                                                                      \
          return BOXPP_RMQ_HANDLER_(static_cast<ServiceType&>(service), std::move(model));                                                                     \
        });                                                                                                                                                    \
    },                                                                                                                                                         \
  });                                                                                                                                                          \
  }                                                                                                                                                            \
  boxpp::RmqResult<BOXPP_RMQ_CURRENT_RESPONSE_TYPE> BOXPP_RMQ_HANDLER_([[maybe_unused]] ServiceType& service,                                                  \
                                                                       [[maybe_unused]] std::shared_ptr<ModelType> BOXPP_PASS_##paramName)

// BOXPP_RMQ(Service, Service& service, Model body): each parameter split into its type and its kind
// (RouteMacros.hpp).
#define BOXPP_RMQ(ServiceType, serviceParameter, parameter) BOXPP_CALL_(BOXPP_RMQ_PAIR_, (ServiceType, BOXPP_SPLIT_(serviceParameter), BOXPP_SPLIT_(parameter)))
