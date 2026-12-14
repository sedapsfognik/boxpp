#include "billing/providers/p2pay/P2PayWidget.hpp"

#include <algorithm>

#include <boxpp/Fatal.hpp>

namespace billing::providers::p2pay
{

std::string sellCurrencyId(billing_api::Currency /*currency*/) noexcept
{
  return "2484c217-7a56-477e-b533-1c29e5e04269";
}

billing_api::LanguageCode widgetLanguage(const std::vector<billing_api::LanguageCode>& availableLanguages,
                                         const std::optional<billing_api::LanguageCode>& appLanguage) noexcept
{
  if (appLanguage && std::find(availableLanguages.begin(), availableLanguages.end(), *appLanguage) != availableLanguages.end())
  {
    return *appLanguage;
  }
  const std::optional<billing_api::LanguageCode> english = billing_api::LanguageCode::create("en").value;
  if (!english)
  {
    boxpp::fatal("\"en\" is not a LanguageCode");
  }
  return *english;
}

std::string widgetUrl(const std::string& paymentUrl, const billing_api::LanguageCode& language) noexcept
{
  return paymentUrl + "&lang=" + language.value();
}

} // namespace billing::providers::p2pay
