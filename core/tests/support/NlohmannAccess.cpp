#include "support/NlohmannAccess.hpp"

#include <utility>

namespace boxpp::test
{

nlohmann::json memberOf(const nlohmann::json& object, const std::string& key)
{
  if (!object.is_object())
  {
    return nlohmann::json(nlohmann::json::value_t::discarded);
  }

  const auto member = object.find(key);
  return member == object.end() ? nlohmann::json(nlohmann::json::value_t::discarded) : *member;
}

void setMember(nlohmann::json& object, const std::string& key, nlohmann::json value)
{
  object.update(nlohmann::json::object({{key, std::move(value)}}));
}

} // namespace boxpp::test
