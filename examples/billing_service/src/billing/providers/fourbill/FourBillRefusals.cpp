#include "billing/providers/fourbill/FourBillRefusals.hpp"

namespace billing::providers::fourbill
{

bool isRefusal(const std::optional<FourBillError>& error) noexcept
{
  if (!error)
  {
    return false;
  }
  return !error->code() || *error->code() != 0;
}

std::string refusalText(std::int32_t statusCode, const std::string& reason, const std::string& body) noexcept
{
  return "response code: '" + std::to_string(statusCode) + "', reason: '" + reason + "', response body: '" + body + "'";
}

} // namespace billing::providers::fourbill
