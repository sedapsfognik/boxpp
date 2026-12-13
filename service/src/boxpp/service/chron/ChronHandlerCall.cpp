#include <functional>
#include <string>

#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/chron/ChronHandlerCall.hpp>

namespace boxpp
{

ChronResult runChronHandler(const ChronRoute& route, const std::function<ChronResult()>& handler) noexcept
{
  return guardHandler("chron",
                      route.name,
                      handler,
                      [](const std::string& what) noexcept
                      {
                        return ChronResult::error("uncaught exception: " + what);
                      });
}

} // namespace boxpp
