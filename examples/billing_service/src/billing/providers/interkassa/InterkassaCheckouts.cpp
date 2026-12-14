#include "billing/providers/interkassa/InterkassaCheckouts.hpp"

#include "generated/cpp/enums/CurrencyConversions.hpp"

#include <algorithm>

namespace billing::providers::interkassa
{

std::optional<InterkassaCheckout> checkoutFor(const InterkassaSettings& settings, std::string_view geo) noexcept
{
  std::optional<InterkassaCheckout> chosen;
  for (const InterkassaCheckout& checkout : settings.checkouts())
  {
    const bool serves = std::find(checkout.geos().begin(), checkout.geos().end(), geo) != checkout.geos().end();
    if (serves && (!chosen || checkout.id() < chosen->id()))
    {
      chosen = checkout;
    }
  }
  return chosen;
}

std::optional<std::string> purseFor(const InterkassaCheckout& checkout, billing_api::Currency currency) noexcept
{
  for (const InterkassaPurse& purse : checkout.purse_ids())
  {
    if (purse.currency() == billing_api::toStringStd(currency))
    {
      return purse.id();
    }
  }
  return std::nullopt;
}

std::map<std::string, std::string> withdrawApiHeaders(const InterkassaSettings& settings, const InterkassaCheckout& checkout) noexcept
{
  return std::map<std::string, std::string>{
    {"Authorization", settings.api_key()},
    {"Ik-Api-Account-Id", checkout.id()},
  };
}

} // namespace billing::providers::interkassa
