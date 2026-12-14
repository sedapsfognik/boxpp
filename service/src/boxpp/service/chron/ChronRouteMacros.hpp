#pragma once

// BOXPP_CHRON — the handler of one scheduled job.
//
// Each handler is registered for a named job whose schedule (interval or cron) the generated
// endpoint header defines (BOXPP_CHRON_ENDPOINT_<op>_NAME / _EVERY_MS / _CRON / _RUN_ON_START).
//
// Usage in a handler .cpp:
//   #include "generated/cpp/service/MyService/endpoints/ChronMyJob.hpp"
//   BOXPP_CHRON(MyService)
//   {
//     // `this` is MyService*: getRedis(), getMysql(), getSettings(), ...
//     return boxpp::ChronResult::ok();   // or ChronResult::error("reason")
//   }

#include <boxpp/service/RouteHelper.hpp>
#include <boxpp/service/RouteMacros.hpp>
#include <boxpp/service/RouteRegistry.hpp>
#include <boxpp/service/chron/ChronHandlerCall.hpp>
#include <boxpp/service/chron/ChronResult.hpp>
#include <boxpp/service/chron/ChronRoute.hpp>
#include <boxpp/service/chron/ChronSchedule.hpp>

// What the generated endpoint header says about the current job.
#define BOXPP_CHRON_CURRENT(suffix) BOXPP_CONCAT(BOXPP_CHRON_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_CHRON_ENDPOINT, suffix))

// The route helper of the handler on the current line (RouteHelper.hpp).
#define BOXPP_CHRON_HELPER_ BOXPP_CONCAT(ChronRouteHelper_, __LINE__)

// BOXPP_CHRON(Service) expands to, in order:
//   1. ChronRouteHelper_<line>: a struct that derives from Service and declares the handler,
//      `boxpp::ChronResult handler()`;
//   2. a constant whose initialiser registers the job for Service (boxpp::registerRoute): its name
//      and schedule from the endpoint header, and a route function that runs the handler through
//      boxpp::runChronHandler;
//   3. the start of the handler's definition: the braces after the macro are its body.
#define BOXPP_CHRON(ServiceType)                                                                                                                               \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_CHRON_HELPER_ : ServiceType                                                                                                                     \
  {                                                                                                                                                            \
    boxpp::ChronResult handler();                                                                                                                              \
  };                                                                                                                                                           \
  [[maybe_unused]] const bool BOXPP_CONCAT(chronRouteRegistered_, __LINE__) = boxpp::registerRoute<ServiceType>(boxpp::ChronRoute{                             \
    .name     = BOXPP_CHRON_CURRENT(_NAME),                                                                                                                    \
    .schedule = boxpp::ChronSchedule::fromEndpoint(BOXPP_CHRON_CURRENT(_EVERY_MS), BOXPP_CHRON_CURRENT(_CRON), BOXPP_CHRON_CURRENT(_RUN_ON_START)),            \
    .handler =                                                                                                                                                 \
      [](boxpp::BaseService& service, const boxpp::ChronRoute& route)                                                                                          \
    {                                                                                                                                                          \
      return boxpp::runChronHandler(route,                                                                                                                     \
                                    [&service]()                                                                                                               \
                                    {                                                                                                                          \
                                      return boxpp::asRouteHelper<BOXPP_CHRON_HELPER_>(static_cast<ServiceType&>(service)).handler();                          \
                                    });                                                                                                                        \
    },                                                                                                                                                         \
  });                                                                                                                                                          \
  }                                                                                                                                                            \
  boxpp::ChronResult BOXPP_CHRON_HELPER_::handler()
