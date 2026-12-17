#include "billing/psps/payplay/PayplayErrorJson.hpp"

#include <nlohmann/json.hpp>

namespace billing::psps::payplay
{

std::string errorJson(std::uint32_t code, const std::string& description) noexcept
{
  const nlohmann::json error = {
    {"error", {{"code", code}, {"description", description}}},
  };

  return error.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace billing::psps::payplay
