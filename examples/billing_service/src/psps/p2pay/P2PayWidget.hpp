#pragma once

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/types/LanguageCode.hpp"

#include <optional>
#include <string>
#include <vector>

namespace billing::psps::p2pay
{

// P2Pay's widget: the currency it sells, its language and the URL the player is sent to.

/// P2Pay's id of the fiat currency the player sells (today's currencyToPpCurrencyIdConverter,
/// P2PayPp.cpp:201-207): UAH's. TODO(billing): every other currency silently gets UAH's id too (bug 6);
/// kept.
std::string getSellCurrencyId(billing_api::Currency currency) noexcept;

/// The widget's language (today's getDepositPageLang, P2PayPp.cpp:209-213): the player's app language when
/// the settings list it, else "en" (which today's default list doesn't hold).
billing_api::LanguageCode getWidgetLanguage(const std::vector<billing_api::LanguageCode>& availableLanguages,
                                            const std::optional<billing_api::LanguageCode>& appLanguage) noexcept;

/// Where the player goes: paymentUrl + "&lang=" + language (P2PayPp.cpp:156). TODO(billing): assumes
/// paymentUrl already has a query string (bug 9); kept.
std::string getWidgetUrl(const std::string& paymentUrl, const billing_api::LanguageCode& language) noexcept;

} // namespace billing::psps::p2pay
