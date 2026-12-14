#pragma once

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/models/providers/InterkassaCheckout.hpp"
#include "generated/cpp/models/providers/InterkassaSettings.hpp"

#include <map>
#include <optional>
#include <string>

#include <string_view>

namespace billing::providers::interkassa
{

// Interkassa's checkouts (payments.inter_kassa.checkouts) and the withdraw API's authentication.

/// The checkout that serves `geo` (a lower-case ISO 3166-1 alpha-2 code): the one with the lowest id among
/// those listing it, as today's getCheckout over a std::set ordered by id (InterkassaP2PPp.cpp:1675-1693).
std::optional<InterkassaCheckout> checkoutFor(const InterkassaSettings& settings, std::string_view geo) noexcept;

/// The checkout's purse for `currency`, named by its ISO letters (today's purseIds.at(currency), which threw
/// when it had none).
std::optional<std::string> purseFor(const InterkassaCheckout& checkout, billing_api::Currency currency) noexcept;

/// The withdraw API's headers for calls made for `checkout`: Authorization (the api_key setting, as is) and
/// Ik-Api-Account-Id (the checkout's id), as today (InterkassaP2PPp.cpp:492-495).
std::map<std::string, std::string> withdrawApiHeaders(const InterkassaSettings& settings, const InterkassaCheckout& checkout) noexcept;

} // namespace billing::providers::interkassa
