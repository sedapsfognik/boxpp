#pragma once

// RmqRoutes.hpp — RMQ endpoint registration infrastructure.
//
// Mirrors the HTTP route registry in Routes.hpp but for RabbitMQ consumers.
// Spec key format: "queue@exchange/routingKey"
//
// Usage in a handler .cpp:
//   #include "generated/cpp/service/MyService/endpoints/RmqMyQueue.hpp"
//   BOXPP_RMQ_1(MyService, "my_queue@my.exchange/my.routing.key", MyModel, body)
//   {
//     return boxpp::RmqResult<MyResponse>(std::make_shared<MyResponse>(...));
//   }

#include <boxpp/service/RmqResult.hpp>
#include <boxpp/service/HttpRoutes.hpp>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <nlohmann/json.hpp>

#include <functional>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Spec string parsing: "queue@exchange/routingKey"
// ---------------------------------------------------------------------------

struct BoxppRmqSpec
{
  std::string queue;
  std::string exchange;
  std::string routingKey;
};

inline BoxppRmqSpec boxpp_parse_rmq_spec(const char* spec)
{
  std::string s(spec);
  auto        atPos    = s.find('@');
  auto        slashPos = s.find('/', atPos + 1);
  return {
    s.substr(0, atPos),
    s.substr(atPos + 1, slashPos - atPos - 1),
    s.substr(slashPos + 1)
  };
}

// ---------------------------------------------------------------------------
// The RabbitMQ connection an endpoint consumes on, and the one its response is
// published on — names from the service spec's resources.rabbitmq, set by the
// generated endpoint header (`connection:` / `response.connection:`).
// ---------------------------------------------------------------------------
#define BOXPP_RMQ_CURRENT_CONNECTION BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _CONNECTION))
#define BOXPP_RMQ_CURRENT_RESPONSE_CONNECTION                                                                          \
  BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_CONNECTION))

// ---------------------------------------------------------------------------
// Body validation helper: parse JSON message into a typed model
// Returns {model, nullopt} on success, {nullptr, error} on failure.
// ---------------------------------------------------------------------------

template<typename Model, typename Validator>
inline std::pair<std::shared_ptr<Model>, std::optional<std::string>> boxpp_rmq_parse_body(const std::string& message)
{
  auto [model, error] = Validator::template create<boxpp::NlohmannJsonReader>(message);
  if (error)
    return { nullptr, error };
  return { model, std::nullopt };
}

// ---------------------------------------------------------------------------
// Response dispatch helper
//
// Serializes the RmqResult model and publishes it to the broker.
// Exchange/routing-key come from endpoint-header macros by default;
// a Publish-strategy result can override them at runtime.
// The message is always acked after this macro (even on error result — nack
// happens in the validation path before we reach here).
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_SEND_RMQ_RESPONSE(result, service, deliveryTag, boxppRmqHandlerMs_)                                                                             \
  do                                                                                                                                                          \
  {                                                                                                                                                           \
    if (!(result).isError())                                                                                                                                  \
    {                                                                                                                                                         \
      using BoxppRmqRespType_ = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE));                                         \
      using BoxppRmqRespVal_  = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_VALIDATOR));                                    \
      std::string boxppRmqMime_ = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_MIME));                                       \
      std::string boxppRmqExch_ = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_EXCHANGE));                                   \
      std::string boxppRmqRK_   = BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_ROUTING_KEY));                                \
      if ((result).getStrategy() == boxpp::RmqResult<BoxppRmqRespType_>::Strategy::Publish)                                                                  \
      {                                                                                                                                                       \
        boxppRmqExch_ = (result).getExchange();                                                                                                              \
        boxppRmqRK_   = (result).getRoutingKey();                                                                                                            \
      }                                                                                                                                                       \
      std::string boxppRmqBody_ = boxpp_serialize_model<BoxppRmqRespType_, BoxppRmqRespVal_>(*(result).getModel(), boxppRmqMime_);                           \
      boxppRmqBody_ = boxpp_inject_debug_data(boxppRmqBody_, (boxppRmqHandlerMs_));                                                                          \
      (service)->getRmq(BOXPP_RMQ_CURRENT_RESPONSE_CONNECTION).publish(boxppRmqExch_, boxppRmqRK_, boxppRmqBody_);                                                                  \
    }                                                                                                                                                         \
    (service)->getRmq(BOXPP_RMQ_CURRENT_CONNECTION).ack((deliveryTag));                                                                                                         \
  } while (0)
// clang-format on

// ---------------------------------------------------------------------------
// Per-service RMQ route type definitions and global registry
// ---------------------------------------------------------------------------

#define BOXPP_DEFINE_RMQ_ROUTE_TYPES(ServiceType, RegistryName)                                                       \
  using ServiceType##_RmqHandlerFn = std::function<void(ServiceType*, const std::string&, uint64_t)>;                 \
  struct ServiceType##_RmqRouteDef                                                                                     \
  {                                                                                                                    \
    BoxppRmqSpec              spec;                                                                                    \
    ServiceType##_RmqHandlerFn handler;                                                                               \
    std::string               connection; /* resources.rabbitmq name */                                               \
  };                                                                                                                   \
  inline std::vector<ServiceType##_RmqRouteDef>& RegistryName()                                                       \
  {                                                                                                                    \
    static std::vector<ServiceType##_RmqRouteDef> routes;                                                             \
    return routes;                                                                                                     \
  }                                                                                                                    \
  namespace                                                                                                            \
  {                                                                                                                    \
  using RmqHandlerFn = ServiceType##_RmqHandlerFn;                                                                    \
  using RmqRouteDef  = ServiceType##_RmqRouteDef;                                                                     \
  }

// Set the service context for RMQ route registration (used in each handler .cpp)
#define BOXPP_RMQ_ROUTES_CONTEXT(ServiceType)                                                                         \
  BOXPP_DEFINE_RMQ_ROUTE_TYPES(ServiceType, ServiceType##RmqRoutes)                                                   \
  namespace boxpp_rmq_route_ctx                                                                                        \
  {                                                                                                                    \
  using CurrentService = ServiceType;                                                                                  \
  inline auto& currentRegistry()                                                                                       \
  {                                                                                                                    \
    return ServiceType##RmqRoutes();                                                                                   \
  }                                                                                                                    \
  }

// ---------------------------------------------------------------------------
// BOXPP_BIND_REGISTERED_RMQ_ROUTES
// Call this inside setupRmqRoutes() — after RabbitMQ is connected — to
// declare/bind all queues and attach message callbacks.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_BIND_REGISTERED_RMQ_ROUTES(ServiceType)                                                                 \
  for (const auto& boxppRmqRoute_ : ServiceType##RmqRoutes())                                                        \
  {                                                                                                                    \
    auto boxppRmqSpec_    = boxppRmqRoute_.spec;                                                                      \
    auto boxppRmqHandler_ = boxppRmqRoute_.handler;                                                                   \
    ServiceType* boxppRmqSelf_ = this;                                                                                \
    boxpp::RmqClient& boxppRmqClient_ = getRmq(boxppRmqRoute_.connection);                                            \
    boxppRmqClient_.declareExchange(boxppRmqSpec_.exchange, "topic");                                                  \
    boxppRmqClient_.declareQueue(boxppRmqSpec_.queue, /*durable=*/true);                                               \
    boxppRmqClient_.bindQueue(boxppRmqSpec_.queue, boxppRmqSpec_.exchange, boxppRmqSpec_.routingKey);                  \
    boxppRmqClient_.consume(                                                                                            \
      boxppRmqSpec_.queue,                                                                                            \
      [boxppRmqSelf_, boxppRmqHandler_, boxppRmqLabel_ = boxppRmqSpec_.queue](const std::string& msg, const std::string&, uint64_t tag)                    \
      {                                                                                                               \
        boxpp::ScopedHandlerLog boxppHandlerLog_("rmq", boxppRmqLabel_); boxppRmqHandler_(boxppRmqSelf_, msg, tag);                                                                    \
      });                                                                                                             \
  }
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_RMQ_1
// Typed RMQ handler with 1 body parameter (JSON).
//
// Usage:
//   #define BOXPP_CURRENT_ENDPOINT handleRmqDealDeck   // set by endpoint header
//   BOXPP_RMQ_1(RngService, "rng_deal_deck_queue@game.events/rng.deal.deck.request", DealDeckRequest, body)
//   {
//     return boxpp::RmqResult<DealDeckResponse>(std::make_shared<DealDeckResponse>(...));
//   }
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_RMQ_1(ServiceType, endpoint, model1, type1)                                                                                                     \
  BOXPP_RMQ_ROUTES_CONTEXT(ServiceType)                                                                                                                       \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CONCAT(RmqRouteHelper_, __LINE__) : boxpp_rmq_route_ctx::CurrentService                                                                        \
  {                                                                                                                                                            \
    boxpp::RmqResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))>                                                     \
      handler(std::shared_ptr<model1> BOXPP_PASS_##type1);                                                                                                    \
  };                                                                                                                                                           \
  struct BOXPP_CONCAT(RmqRouteReg_, __LINE__)                                                                                                                  \
  {                                                                                                                                                            \
    BOXPP_CONCAT(RmqRouteReg_, __LINE__)()                                                                                                                     \
    {                                                                                                                                                          \
      boxpp_rmq_route_ctx::currentRegistry().push_back(                                                                                                       \
        { boxpp_parse_rmq_spec(endpoint),                                                                                                                      \
          [](boxpp_rmq_route_ctx::CurrentService* self, const std::string& message, uint64_t deliveryTag)                                                      \
          {                                                                                                                                                    \
            auto [BOXPP_PASS_##type1, boxppBodyErr_] = boxpp_rmq_parse_body<model1, model1##Validator>(message);     \
            if (boxppBodyErr_)                                                                                                                                 \
            {                                                                                                                                                  \
              self->getRmq(BOXPP_RMQ_CURRENT_CONNECTION).nack(deliveryTag, /*requeue=*/false);                                                                                      \
              return;                                                                                                                                          \
            }                                                                                                                                                  \
            auto boxpp_rmq_t0_         = std::chrono::steady_clock::now();                                                                        \
            auto result                  = reinterpret_cast<BOXPP_CONCAT(RmqRouteHelper_, __LINE__)*>(self)->handler(BOXPP_PASS_##type1); \
            auto boxpp_rmq_handler_ms_   = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - boxpp_rmq_t0_).count(); \
            BOXPP_SEND_RMQ_RESPONSE(result, self, deliveryTag, boxpp_rmq_handler_ms_);                                                                        \
          },                                                                                                                                                   \
          BOXPP_RMQ_CURRENT_CONNECTION });                                                                                                                                                \
    }                                                                                                                                                          \
  };                                                                                                                                                           \
  static BOXPP_CONCAT(RmqRouteReg_, __LINE__) BOXPP_CONCAT(rmqRouteRegInstance_, __LINE__);                                                                    \
  }                                                                                                                                                            \
  boxpp::RmqResult<BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _RESPONSE_TYPE))>              \
    BOXPP_CONCAT(RmqRouteHelper_, __LINE__)::handler(std::shared_ptr<model1> BOXPP_PASS_##type1)
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_RMQ — variadic public macro, dispatches by argument count.
//
//   BOXPP_RMQ(Service, "spec")                        → BOXPP_RMQ_0 (no body)
//   BOXPP_RMQ(Service, "spec", ModelType, paramName)  → BOXPP_RMQ_1 (body param)
// ---------------------------------------------------------------------------
#define BOXPP_RMQ_PICK(_1, _2, _3, _4, NAME, ...) NAME
#define BOXPP_RMQ(...) BOXPP_RMQ_PICK(__VA_ARGS__, BOXPP_RMQ_1, BOXPP_RMQ_1, BOXPP_RMQ_0, BOXPP_RMQ_0)(__VA_ARGS__)
