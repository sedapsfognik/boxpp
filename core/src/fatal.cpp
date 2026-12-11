#include <cstdio>
#include <cstdlib>

#include <boxpp/fatal.hpp>

namespace boxpp
{

void fatal(const std::string_view message) noexcept
{
  std::fprintf(stderr, "boxpp fatal: %.*s\n", static_cast<int>(message.size()), message.data());
  std::fflush(stderr);
  std::abort(); // safe: boxpp::fatal is the one abort
}

} // namespace boxpp
