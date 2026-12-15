#pragma once

// BOXPP_CHRON — the handler of one scheduled job.
//
// Each handler is registered for a named job whose schedule (interval or cron) the generated
// endpoint header defines (BOXPP_CHRON_ENDPOINT_<op>_NAME / _EVERY_MS / _CRON / _RUN_ON_START).
//
// Usage in a handler .cpp:
//   #include "generated/cpp/service/MyService/endpoints/ChronMyJob.hpp"
//   #include "MyService.hpp"
//   BOXPP_CHRON(MyService, MyService& service)
//   {
//     return service.refreshRates();   // a boxpp::ChronResult: ok(), or error("reason")
//   }

#include <boxpp/service/RouteMacros.hpp>
#include <boxpp/service/RouteRegistry.hpp>
#include <boxpp/service/chron/ChronHandlerCall.hpp>
#include <boxpp/service/chron/ChronResult.hpp>
#include <boxpp/service/chron/ChronRoute.hpp>
#include <boxpp/service/chron/ChronSchedule.hpp>

// What the generated endpoint header says about the current job.
#define BOXPP_CHRON_CURRENT(suffix) BOXPP_CONCAT(BOXPP_CHRON_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_CHRON_ENDPOINT, suffix))

// The handler on the current line: a plain, file-local function named after the line
// (HttpRouteMacros.hpp says why `static`).
#define BOXPP_CHRON_HANDLER_ BOXPP_CONCAT(chronHandler_, __LINE__)

// BOXPP_CHRON(Service, Service& service) expands to, in order:
//   1. the check of the service parameter (RouteMacros.hpp, BOXPP_CHECK_SERVICE_);
//   2. the declaration of the handler, `static boxpp::ChronResult chronHandler_<line>(Service& service)`;
//   3. a constant whose initialiser registers the job for the generated base of Service
//      (boxpp::registerRoute<Service::GeneratedBase>): its name and schedule from the endpoint
//      header, and a route function that runs the handler on the service cast to Service through
//      boxpp::runChronHandler;
//   4. the start of the handler's definition: the braces after the macro are its body.
#define BOXPP_CHRON_PAIR_(ServiceType, ServiceParameter, serviceKind)                                                                                          \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  BOXPP_CHECK_SERVICE_(ServiceType, ServiceParameter, serviceKind)                                                                                             \
  }                                                                                                                                                            \
  static boxpp::ChronResult BOXPP_CHRON_HANDLER_([[maybe_unused]] ServiceType& service);                                                                       \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  [[maybe_unused]] const bool BOXPP_CONCAT(chronRouteRegistered_, __LINE__) = boxpp::registerRoute<ServiceType::GeneratedBase>(boxpp::ChronRoute{              \
    .name     = BOXPP_CHRON_CURRENT(_NAME),                                                                                                                    \
    .schedule = boxpp::ChronSchedule::fromEndpoint(BOXPP_CHRON_CURRENT(_EVERY_MS), BOXPP_CHRON_CURRENT(_CRON), BOXPP_CHRON_CURRENT(_RUN_ON_START)),            \
    .handler =                                                                                                                                                 \
      [](boxpp::BaseService& service, const boxpp::ChronRoute& route)                                                                                          \
    {                                                                                                                                                          \
      return boxpp::runChronHandler(route,                                                                                                                     \
                                    [&service]()                                                                                                               \
                                    {                                                                                                                          \
                                      return BOXPP_CHRON_HANDLER_(static_cast<ServiceType&>(service));                                                         \
                                    });                                                                                                                        \
    },                                                                                                                                                         \
  });                                                                                                                                                          \
  }                                                                                                                                                            \
  boxpp::ChronResult BOXPP_CHRON_HANDLER_([[maybe_unused]] ServiceType& service)

// BOXPP_CHRON(Service, Service& service): the service parameter split into its type and its kind
// (RouteMacros.hpp).
#define BOXPP_CHRON(ServiceType, serviceParameter) BOXPP_CALL_(BOXPP_CHRON_PAIR_, (ServiceType, BOXPP_SPLIT_(serviceParameter)))
