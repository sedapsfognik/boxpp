#include <chrono>

#include <boxpp/service/HandlerTiming.hpp>

namespace boxpp
{

double millisecondsSince(const std::chrono::steady_clock::time_point start) noexcept
{
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

} // namespace boxpp
