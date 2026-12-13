#include <vector>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/chron/ChronRouteBinding.hpp>
#include <boxpp/service/chron/ChronScheduler.hpp>

namespace boxpp
{

void bindChronRoutes(BaseService& service, const std::vector<ChronRoute>& routes) noexcept
{
  for (const ChronRoute& route : routes)
  {
    service.getChronScheduler().addJob(route.name,
                                       route.schedule,
                                       [&service, route]()
                                       {
                                         return route.handler(service, route);
                                       });
  }
}

} // namespace boxpp
