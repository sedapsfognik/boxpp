#pragma once

#include "generated/cpp/models/providers/KvitumPaymentPageQuery.hpp"
#include "generated/cpp/types/LanguageCode.hpp"
#include "generated/cpp/types/Url.hpp"

#include <optional>
#include <string>
#include <vector>

namespace billing::providers::kvitum
{

// Kvitum's hosted payment page: the URL billing gives the player (protocol/spec/clients/KvitumApi.yaml).

/// The page's language (today's getDepositPageLanguageCode, KvitumPp.cpp:363-369): the player's app
/// language when the settings list it and it isn't "ua", else "uk" (Kvitum's Ukrainian; not "en").
/// TODO(billing): app codes and Kvitum's codes are mixed in one list; a port should map them (bug 18); kept.
billing_api::LanguageCode pageLanguage(const std::vector<billing_api::LanguageCode>& pageLanguages,
                                       const std::optional<billing_api::LanguageCode>& appLanguage) noexcept;

/// <baseUrl>/{lang}/pay?amount=…&currency=…&shop_id=…&sign=…&shop_order_id=…&failed_url=…&success_url=…
/// &customer_id=…&callback_url=…&callback_rejected_url=…, in today's order (KvitumPp.cpp:283-296).
/// TODO(billing): the values are not percent-encoded, so a setting with '&' or '?' breaks the URL
/// (bug 10); kept. Today: KvitumPp.cpp:290-296.
std::string pageUrl(const billing_api::Url& baseUrl, const KvitumPaymentPageQuery& query) noexcept;

} // namespace billing::providers::kvitum
