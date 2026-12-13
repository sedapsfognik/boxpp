#include <algorithm>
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

std::vector<std::string>
checkResourceNames(const std::string& kind, const std::vector<std::string>& declared, const std::vector<std::string>& configured) noexcept
{
  std::vector<std::string> errors;
  for (auto entry = configured.begin(); entry != configured.end(); ++entry)
  {
    if (std::find(configured.begin(), entry, *entry) != entry)
    {
      errors.push_back("settings '" + kind + "' has two entries named '" + *entry + "'");
    }
    else if (std::find(declared.begin(), declared.end(), *entry) == declared.end())
    {
      errors.push_back("settings '" + kind + "' has an entry '" + *entry + "' that the service spec does not declare (resources." + kind + ": " +
                       joinResourceNames(declared) + ")");
    }
  }
  for (const std::string& name : declared)
  {
    if (std::find(configured.begin(), configured.end(), name) == configured.end())
    {
      errors.push_back("the service spec declares " + kind + " '" + name + "' but settings '" + kind + "' has no entry named '" + name + "'");
    }
  }
  return errors;
}

} // namespace boxpp
