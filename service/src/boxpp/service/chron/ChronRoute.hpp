#pragma once

#include <functional>
#include <string>

#include <boxpp/service/chron/ChronResult.hpp>
#include <boxpp/service/chron/ChronSchedule.hpp>

namespace boxpp
{

class BaseService;

/// One job a service runs (`chron/<job>` in its spec), as BOXPP_CHRON registers it
/// (ChronRouteMacros.hpp) and bindChronRoutes (ChronRouteBinding.hpp) schedules it.
struct ChronRoute
{
  std::string name; ///< the job's name, for the logs
  ChronSchedule schedule;
  /// Runs the job's handler (boxpp::runChronHandler); gets its own route.
  std::function<ChronResult(BaseService& service, const ChronRoute& route)> handler;
};

} // namespace boxpp
