#pragma once

// RmqRoutes.hpp — RabbitMQ consumer registration.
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
//   BOXPP_RMQ(MyService, StoreNote, body)       // body: the validated StoreNote
//   {
//     return boxpp::RmqResult<NoteStored>(...); // published on the response's exchange / routing key
//   }
//
// Without `response:` the handler returns boxpp::RmqAck::ok() / ::makeError().
// A message that does not parse or validate, has no or an unknown family
// value, or whose handler returns an error is nacked (not requeued); otherwise
// it is acked after the response is published.

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/RouteCommon.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <boxpp/service/rmq/RmqDispatch.hpp>
#include <boxpp/service/rmq/RmqResult.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <type_traits>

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

// ---------------------------------------------------------------------------
// Body validation: the message JSON → the typed model.
// ---------------------------------------------------------------------------
namespace boxpp
{
template<typename Model, typename Validator>
inline std::pair<std::shared_ptr<Model>, std::optional<std::string>> rmqParseBody(const std::string& message) noexcept
{
  const auto [model, error] = Validator::template create<boxpp::NlohmannJsonReader>(message);
  if (error)
  {
    return {nullptr, error};
  }
  return {model, std::nullopt};
}
} // namespace boxpp

// ---------------------------------------------------------------------------
// After the handler: nack an error; otherwise publish the response (if any),
// then ack. A template, so a handler without a response (Resp = void) never
// instantiates the publishing part.
// ---------------------------------------------------------------------------
namespace boxpp
{
template<typename Resp, typename RespValidator, typename Service>
inline void rmqFinish(Service* self,
                      const boxpp::RmqResult<Resp>& result,
                      uint64_t deliveryTag,
                      double handlerMs,
                      const char* label,
                      const char* connection,
                      [[maybe_unused]] const char* responseConnection,
                      [[maybe_unused]] const char* exchange,
                      [[maybe_unused]] const char* routingKey) noexcept
{
  auto& rmq = self->getRmq(connection);
  if (result.isError())
  {
    spdlog::warn("[rmq] {}: {} — nacked{}", label, *result.getError(), result.shouldRequeue() ? " and requeued" : "");
    rmq.nack(deliveryTag, /*requeue=*/result.shouldRequeue());
    return;
  }
  if constexpr (!std::is_void_v<Resp>)
  {
    const bool publishTo   = result.getStrategy() == boxpp::RmqResult<Resp>::Strategy::Publish;
    const std::string exch = publishTo ? result.getExchange() : std::string(exchange);
    const std::string key  = publishTo ? result.getRoutingKey() : std::string(routingKey);
    const auto model       = result.getModel();
    if (!model)
    {
      spdlog::error("[rmq] {}: the handler returned no model — nacked", label);
      rmq.nack(deliveryTag, /*requeue=*/false);
      return;
    }
    const auto written = boxpp::serializeModel<Resp, RespValidator>(*model, "application/json");
    if (!written.data)
    {
      spdlog::error("[rmq] {}: {} — nacked", label, written.error.value_or("nothing written"));
      rmq.nack(deliveryTag, /*requeue=*/false);
      return;
    }
    self->getRmq(responseConnection).publish(exch, key, boxpp::injectDebugData(*written.data, handlerMs));
  }
  rmq.ack(deliveryTag);
}
} // namespace boxpp

// ---------------------------------------------------------------------------
// Per-service route registry: one entry per rmq/<connection>/<queue>/<Model>.
// ---------------------------------------------------------------------------
#define BOXPP_DEFINE_RMQ_ROUTE_TYPES(ServiceType, RegistryName)                                                                                                \
  using ServiceType##_RmqHandlerFn = std::function<void(ServiceType*, const std::string&, uint64_t)>;                                                          \
  struct ServiceType##_RmqRouteDef                                                                                                                             \
  {                                                                                                                                                            \
    std::string connection; /* resources.rabbitmq name */                                                                                                      \
    std::string queue;                                                                                                                                         \
    std::string discriminator;      /* the family field's value as JSON; "" for one message */                                                                 \
    std::string label;              /* queue/Model, for the logs */                                                                                            \
    std::string responseConnection; /* "" without a response */                                                                                                \
    std::string responseExchange;   /* declared at setup, like a binding's */                                                                                  \
    ServiceType##_RmqHandlerFn handler;                                                                                                                        \
  };                                                                                                                                                           \
  inline std::vector<ServiceType##_RmqRouteDef>& RegistryName()                                                                                                \
  {                                                                                                                                                            \
    static std::vector<ServiceType##_RmqRouteDef> routes;                                                                                                      \
    return routes;                                                                                                                                             \
  }

// Set the service context for RMQ route registration (used in each handler .cpp)
#define BOXPP_RMQ_ROUTES_CONTEXT(ServiceType)                                                                                                                  \
  BOXPP_DEFINE_RMQ_ROUTE_TYPES(ServiceType, ServiceType##RmqRoutes)                                                                                            \
  namespace boxpp_rmq_route_ctx                                                                                                                                \
  {                                                                                                                                                            \
  using CurrentService = ServiceType;                                                                                                                          \
  inline auto& currentRegistry()                                                                                                                               \
  {                                                                                                                                                            \
    return ServiceType##RmqRoutes();                                                                                                                           \
  }                                                                                                                                                            \
  }

// ---------------------------------------------------------------------------
// BOXPP_BIND_REGISTERED_RMQ_ROUTES(Service, queues) — inside setupRmqRoutes(),
// after RabbitMQ is connected: declare and bind every queue, and consume it
// with one consumer that dispatches each message by the queue's family field.
// `queues` is the generated std::vector<boxpp::RmqQueueDef>.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_BIND_REGISTERED_RMQ_ROUTES(ServiceType, queues)                                                     \
  for (const boxpp::RmqQueueDef& boxppRmqQueue_ : queues)                                                         \
  {                                                                                                               \
    ServiceType* const boxppRmqSelf_   = this;                                                                    \
    boxpp::RmqClient& boxppRmqClient_ = getRmq(boxppRmqQueue_.connection);                                        \
    boxppRmqClient_.declareQueue(boxppRmqQueue_.queue, /*durable=*/true);                                         \
    for (const auto& [boxppRmqExchange_, boxppRmqKey_] : boxppRmqQueue_.bindings)                                 \
    {                                                                                                             \
      boxppRmqClient_.declareExchange(boxppRmqExchange_, "topic");                                                \
      boxppRmqClient_.bindQueue(boxppRmqQueue_.queue, boxppRmqExchange_, boxppRmqKey_);                           \
    }                                                                                                             \
    std::map<std::string, ServiceType##_RmqRouteDef> boxppRmqHandlers_;                                           \
    for (const auto& boxppRmqRoute_ : ServiceType##RmqRoutes())                                                   \
      if (boxppRmqRoute_.connection == boxppRmqQueue_.connection && boxppRmqRoute_.queue == boxppRmqQueue_.queue) \
      {                                                                                                           \
        boxppRmqHandlers_.insert_or_assign(boxppRmqRoute_.discriminator, boxppRmqRoute_);                         \
        /* A response's exchange must exist before the first publish: publishing to a missing */                  \
        /* exchange closes the channel, and the queue's consumer with it. */                                     \
        if (!boxppRmqRoute_.responseExchange.empty())                                                             \
          getRmq(boxppRmqRoute_.responseConnection).declareExchange(boxppRmqRoute_.responseExchange, "topic");   \
      }                                                                                                           \
    if (boxppRmqHandlers_.empty())                                                                                \
      spdlog::error("[rmq] queue {} has no handler — every message will be nacked", boxppRmqQueue_.queue);        \
    boxppRmqClient_.consume(                                                                                      \
      boxppRmqQueue_.queue,                                                                                       \
      [boxppRmqSelf_, boxppRmqHandlers_, boxppRmqQueue_](const std::string& msg, const std::string&, uint64_t tag) \
      {                                                                                                           \
        std::string boxppRmqValue_;                                                                               \
        if (!boxppRmqQueue_.field.empty())                                                                        \
        {                                                                                                         \
          const auto boxppRmqDisc_ = boxpp::rmqDiscriminator(msg, boxppRmqQueue_.field);                          \
          if (!boxppRmqDisc_.value)                                                                               \
          {                                                                                                       \
            spdlog::warn("[rmq] {}: {} — nacked", boxppRmqQueue_.queue, boxppRmqDisc_.error);                     \
            boxppRmqSelf_->getRmq(boxppRmqQueue_.connection).nack(tag, /*requeue=*/false);                        \
            return;                                                                                               \
          }                                                                                                       \
          boxppRmqValue_ = *boxppRmqDisc_.value;                                                                  \
        }                                                                                                         \
        const auto boxppRmqIt_ = boxppRmqHandlers_.find(boxppRmqValue_);                                          \
        if (boxppRmqIt_ == boxppRmqHandlers_.end())                                                               \
        {                                                                                                         \
          spdlog::warn("[rmq] {}: no message with {} {} — nacked", boxppRmqQueue_.queue, boxppRmqQueue_.field,    \
                       boxppRmqValue_);                                                                           \
          boxppRmqSelf_->getRmq(boxppRmqQueue_.connection).nack(tag, /*requeue=*/false);                          \
          return;                                                                                                 \
        }                                                                                                         \
        boxpp::ScopedHandlerLog boxppHandlerLog_("rmq", boxppRmqIt_->second.label);                               \
        boxppRmqIt_->second.handler(boxppRmqSelf_, msg, tag);                                                     \
      });                                                                                                         \
  }
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_RMQ(Service, Model, body) — the handler of one message of a queue. The
// body is validated as <Model> before the handler runs; the queue, the field
// value and the response come from the included endpoint header.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_RMQ_1(ServiceType, model1, type1)                                                                           \
  BOXPP_RMQ_ROUTES_CONTEXT(ServiceType)                                                                                   \
  namespace                                                                                                               \
  {                                                                                                                       \
  struct BOXPP_CONCAT(RmqRouteHelper_, __LINE__) : boxpp_rmq_route_ctx::CurrentService                                   \
  {                                                                                                                       \
    boxpp::RmqResult<BOXPP_RMQ_CURRENT_RESPONSE_TYPE> handler(std::shared_ptr<model1> BOXPP_PASS_##type1);       \
  };                                                                                                                      \
  struct BOXPP_CONCAT(RmqRouteReg_, __LINE__)                                                                             \
  {                                                                                                                       \
    BOXPP_CONCAT(RmqRouteReg_, __LINE__)()                                                                                \
    {                                                                                                                     \
      boxpp_rmq_route_ctx::currentRegistry().push_back(                                                                   \
        { BOXPP_RMQ_CURRENT_CONNECTION, BOXPP_RMQ_CURRENT_QUEUE, BOXPP_RMQ_CURRENT_DISCRIMINATOR, BOXPP_RMQ_CURRENT_LABEL, \
          BOXPP_RMQ_CURRENT_RESPONSE_CONNECTION, BOXPP_RMQ_CURRENT_RESPONSE_EXCHANGE,                                      \
          [](boxpp_rmq_route_ctx::CurrentService* self, const std::string& message, uint64_t deliveryTag)                 \
          {                                                                                                               \
            const auto [BOXPP_PASS_##type1, boxppBodyErr_] = boxpp::rmqParseBody<model1, model1##Validator>(message);    \
            if (boxppBodyErr_)                                                                                            \
            {                                                                                                             \
              spdlog::warn("[rmq] {}: {} — nacked", BOXPP_RMQ_CURRENT_LABEL, *boxppBodyErr_);                             \
              self->getRmq(BOXPP_RMQ_CURRENT_CONNECTION).nack(deliveryTag, /*requeue=*/false);                            \
              return;                                                                                                     \
            }                                                                                                             \
            const auto boxppRmqT0_ = std::chrono::steady_clock::now();                                                    \
            const auto result = boxpp::guardHandler(                                                                                                   \
              "rmq", BOXPP_RMQ_CURRENT_LABEL,                                                                                                          \
              [&] { return reinterpret_cast<BOXPP_CONCAT(RmqRouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##type1); }, /* safe: the empty route helper, see service-runtime.md */ \
              [](std::string what) noexcept                                                                                                            \
              { return boxpp::RmqResult<BOXPP_RMQ_CURRENT_RESPONSE_TYPE>::makeError("uncaught exception: " + what); });                                \
            const double boxppRmqMs_ =                                                                                    \
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxppRmqT0_).count();          \
            boxpp::rmqFinish<BOXPP_RMQ_CURRENT_RESPONSE_TYPE, BOXPP_RMQ_CURRENT_RESPONSE_VALIDATOR>(                      \
              self, result, deliveryTag, boxppRmqMs_, BOXPP_RMQ_CURRENT_LABEL, BOXPP_RMQ_CURRENT_CONNECTION,              \
              BOXPP_RMQ_CURRENT_RESPONSE_CONNECTION, BOXPP_RMQ_CURRENT_RESPONSE_EXCHANGE,                                 \
              BOXPP_RMQ_CURRENT_RESPONSE_ROUTING_KEY);                                                                    \
          } });                                                                                                           \
    }                                                                                                                     \
  };                                                                                                                      \
  static BOXPP_CONCAT(RmqRouteReg_, __LINE__) BOXPP_CONCAT(rmqRouteRegInstance_, __LINE__);                               \
  }                                                                                                                       \
  boxpp::RmqResult<BOXPP_RMQ_CURRENT_RESPONSE_TYPE> BOXPP_CONCAT(RmqRouteHelper_, __LINE__)::handler(                     \
    std::shared_ptr<model1> BOXPP_PASS_##type1)
// clang-format on

// BOXPP_RMQ(Service, Model, body) — the public macro.
#define BOXPP_RMQ(ServiceType, model1, type1) BOXPP_RMQ_1(ServiceType, model1, type1)
