#include <string>
#include <vector>

#include <boxpp/service/ResourceNames.hpp>

namespace boxpp
{

std::string joinResourceNames(const std::vector<std::string>& names) noexcept
{
  if (names.empty())
  {
    return "none";
  }

  std::string joined;
  for (const std::string& name : names)
  {
    joined += (joined.empty() ? "" : ", ") + name;
  }

  return joined;
}

} // namespace boxpp
