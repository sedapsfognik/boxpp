#pragma once

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/KvitumCurrencyCode.hpp"

#include <optional>

#include <string_view>

namespace billing::providers::kvitum
{

// Kvitum's currency codes (ISO 4217 numeric) and billing's currencies, both ways (today's
// currencyToKvitumCurrencyCode and kvitumCurrencyCodeToCurrency, KvitumPp.cpp:371-404).
// TODO(billing): the same ISO 4217 table is written again in MonoFop (bug 20); kept per provider.

/// The code Kvitum knows `currency` by, std::nullopt for a currency it doesn't take.
std::optional<billing_api::KvitumCurrencyCode> kvitumCodeOf(billing_api::Currency currency) noexcept;

/// The currency a Kvitum code names.
billing_api::Currency currencyOf(billing_api::KvitumCurrencyCode code) noexcept;

/// The currency a callback's `ps_currency` names (decimal text), std::nullopt when it isn't one of Kvitum's.
std::optional<billing_api::Currency> currencyOfCodeText(std::string_view text) noexcept;

} // namespace billing::providers::kvitum
