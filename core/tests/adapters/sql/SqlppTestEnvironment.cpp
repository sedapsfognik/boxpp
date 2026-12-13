#include "adapters/sql/SqlppTestEnvironment.hpp"

#include <cstdlib>

#include <boxpp/adapters/detail/NumberText.hpp>

namespace sqlpp_it
{

std::string env(const char* name, const char* fallback)
{
  const char* const value = std::getenv(name);
  return value ? std::string(value) : std::string(fallback);
}

std::optional<std::uint16_t> port(const char* name, const char* fallback)
{
  return boxpp::detail::numberFromText<std::uint16_t>(env(name, fallback));
}

} // namespace sqlpp_it
