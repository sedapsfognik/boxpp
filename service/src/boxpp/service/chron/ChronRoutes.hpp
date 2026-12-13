#pragma once

// ChronRoutes.hpp — scheduled-job (chron) registration infrastructure.
//
// Mirrors WsRoutes.hpp / RmqRoutes.hpp but for periodic jobs. Each handler is
// registered for a named job whose schedule (interval or cron) is defined in a
// generated endpoint header via BOXPP_CHRON_ENDPOINT_* macros.
//
// Usage in a handler .cpp:
//   #include "generated/cpp/service/MyService/endpoints/ChronMyJob.hpp"
//   BOXPP_CHRON(MyService)
//   {
//     // `this` is MyService* — getRedis(), getMysql(), getSettings(), ...
//     return boxpp::ChronResult::ok();   // or ChronResult::error("reason")
//   }

#include <functional>
#include <string>
#include <vector>

#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/RouteCommon.hpp>
#include <boxpp/service/chron/ChronResult.hpp>
#include <boxpp/service/chron/ChronScheduler.hpp>

// ---------------------------------------------------------------------------
// Per-service chron route type definitions and global registry
// ---------------------------------------------------------------------------

#define BOXPP_DEFINE_CHRON_ROUTE_TYPES(ServiceType, RegistryName)                                                                                              \
  using ServiceType##_ChronHandlerFn = std::function<boxpp::ChronResult(ServiceType*)>;                                                                        \
  struct ServiceType##_ChronRouteDef                                                                                                                           \
  {                                                                                                                                                            \
    std::string name;                                                                                                                                          \
    boxpp::ChronSchedule schedule;                                                                                                                             \
    ServiceType##_ChronHandlerFn handler;                                                                                                                      \
  };                                                                                                                                                           \
  inline std::vector<ServiceType##_ChronRouteDef>& RegistryName()                                                                                              \
  {                                                                                                                                                            \
    static std::vector<ServiceType##_ChronRouteDef> routes;                                                                                                    \
    return routes;                                                                                                                                             \
  }                                                                                                                                                            \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  using ChronHandlerFn = ServiceType##_ChronHandlerFn;                                                                                                         \
  using ChronRouteDef  = ServiceType##_ChronRouteDef;                                                                                                          \
  }

// Set the service context for chron route registration (used in each handler .cpp)
#define BOXPP_CHRON_ROUTES_CONTEXT(ServiceType)                                                                                                                \
  BOXPP_DEFINE_CHRON_ROUTE_TYPES(ServiceType, ServiceType##ChronRoutes)                                                                                        \
  namespace boxpp_chron_route_ctx                                                                                                                              \
  {                                                                                                                                                            \
  using CurrentService = ServiceType;                                                                                                                          \
  inline auto& currentRegistry()                                                                                                                               \
  {                                                                                                                                                            \
    return ServiceType##ChronRoutes();                                                                                                                         \
  }                                                                                                                                                            \
  }

// ---------------------------------------------------------------------------
// BOXPP_BIND_REGISTERED_CHRON_ROUTES
// Call this inside setupChronRoutes() to register every job with the scheduler.
// The scheduler is started separately (after routes are bound).
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_BIND_REGISTERED_CHRON_ROUTES(ServiceType)                                                                 \
  for (const auto& boxppChronRoute_ : ServiceType##ChronRoutes())                                                      \
  {                                                                                                                      \
    ServiceType* const boxppChronSelf_    = this;                                                                      \
    const auto         boxppChronHandler_ = boxppChronRoute_.handler;                                                  \
    getChronScheduler().addJob(                                                                                         \
      boxppChronRoute_.name,                                                                                            \
      boxppChronRoute_.schedule,                                                                                        \
      [boxppChronSelf_, boxppChronHandler_]() { return boxppChronHandler_(boxppChronSelf_); });                        \
  }
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_CHRON_0 — chron handler (no parameters; side-effecting job)
//
// The job name and schedule come from the generated endpoint header macros:
//   BOXPP_CURRENT_CHRON_ENDPOINT
//   BOXPP_CHRON_ENDPOINT_<op>_NAME / _EVERY_MS / _CRON / _RUN_ON_START
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_CHRON_0(ServiceType)                                                                                                            \
  BOXPP_CHRON_ROUTES_CONTEXT(ServiceType)                                                                                                     \
  namespace                                                                                                                                   \
  {                                                                                                                                           \
  struct BOXPP_CONCAT(ChronRouteHelper_, __LINE__) : boxpp_chron_route_ctx::CurrentService                                                   \
  {                                                                                                                                           \
    boxpp::ChronResult handler();                                                                                                    \
  };                                                                                                                                          \
  struct BOXPP_CONCAT(ChronRouteReg_, __LINE__)                                                                                               \
  {                                                                                                                                           \
    BOXPP_CONCAT(ChronRouteReg_, __LINE__)()                                                                                                  \
    {                                                                                                                                         \
      boxpp_chron_route_ctx::currentRegistry().push_back(                                                                                     \
        { BOXPP_CONCAT(BOXPP_CHRON_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_CHRON_ENDPOINT, _NAME)),                                             \
          boxpp::makeChronSchedule(                                                                                                           \
            BOXPP_CONCAT(BOXPP_CHRON_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_CHRON_ENDPOINT, _EVERY_MS)),                                       \
            BOXPP_CONCAT(BOXPP_CHRON_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_CHRON_ENDPOINT, _CRON)),                                           \
            BOXPP_CONCAT(BOXPP_CHRON_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_CHRON_ENDPOINT, _RUN_ON_START))),                                  \
          [](boxpp_chron_route_ctx::CurrentService* self)                                                                                     \
          {                                                                                                                                   \
            return boxpp::guardHandler(                                                                                                                \
              "chron", BOXPP_CONCAT(BOXPP_CHRON_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_CHRON_ENDPOINT, _NAME)),                                         \
              [&] { return reinterpret_cast<BOXPP_CONCAT(ChronRouteHelper_, __LINE__)*>(self)->handler(); }, /* safe: the empty route helper, see service-runtime.md */ \
              [](std::string what) noexcept { return boxpp::ChronResult::error("uncaught exception: " + what); });                                     \
          } });                                                                                                                               \
    }                                                                                                                                         \
  };                                                                                                                                          \
  static BOXPP_CONCAT(ChronRouteReg_, __LINE__) BOXPP_CONCAT(chronRouteRegInstance_, __LINE__);                                               \
  }                                                                                                                                           \
  boxpp::ChronResult BOXPP_CONCAT(ChronRouteHelper_, __LINE__)::handler()
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_CHRON — public macro.
//   BOXPP_CHRON(Service) → BOXPP_CHRON_0
// ---------------------------------------------------------------------------
#define BOXPP_CHRON(...) BOXPP_CHRON_0(__VA_ARGS__)
