#include "billing/providers/kvitum/KvitumPaymentPage.hpp"

#include "generated/cpp/enums/KvitumCurrencyCodeConversions.hpp"

#include <algorithm>

#include <boxpp/Fatal.hpp>

namespace billing::providers::kvitum
{

namespace
{

billing_api::LanguageCode ukrainian() noexcept
{
  const std::optional<billing_api::LanguageCode> code = billing_api::LanguageCode::create("uk").value;
  if (!code)
  {
    boxpp::fatal("\"uk\" is not a LanguageCode");
  }
  return *code;
}

} // namespace

billing_api::LanguageCode pageLanguage(const std::vector<billing_api::LanguageCode>& pageLanguages,
                                       const std::optional<billing_api::LanguageCode>& appLanguage) noexcept
{
  if (!appLanguage || appLanguage->value() == "ua")
  {
    return ukrainian();
  }
  const bool listed = std::find(pageLanguages.begin(), pageLanguages.end(), *appLanguage) != pageLanguages.end();
  return listed ? *appLanguage : ukrainian();
}

std::string pageUrl(const billing_api::Url& baseUrl, const KvitumPaymentPageQuery& query) noexcept
{
  return baseUrl.value() + "/" + query.lang().value() + "/pay?amount=" + std::to_string(query.amount()) +
         "&currency=" + std::to_string(billing_api::toInt(query.currency())) + "&shop_id=" + std::to_string(query.shop_id()) + "&sign=" + query.sign() +
         "&shop_order_id=" + query.shop_order_id().value() + "&failed_url=" + query.failed_url().value() + "&success_url=" + query.success_url().value() +
         "&customer_id=" + std::to_string(query.customer_id().value()) + "&callback_url=" + query.callback_url().value() +
         "&callback_rejected_url=" + query.callback_rejected_url().value();
}

} // namespace billing::providers::kvitum
