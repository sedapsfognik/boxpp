#include "billing/providers/insideex/InsideExErrorJson.hpp"

#include <nlohmann/json.hpp>

namespace billing::providers::insideex
{

std::string errorJson(std::uint32_t code, const std::string& description) noexcept
{
  const nlohmann::json error = {
    {"error", {{"code", code}, {"description", description}}},
  };
  return error.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace billing::providers::insideex
