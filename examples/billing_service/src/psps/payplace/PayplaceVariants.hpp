#pragma once

#include "generated/cpp/enums/PayplaceService.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/psps/PayplaceAccounts.hpp"
#include "generated/cpp/models/psps/PayplaceSettings.hpp"

#include <optional>
#include <string>

namespace billing::psps::payplace
{

// What tells Payplace's three providers apart (today's PayplaceIbanPp, PayplaceCardPp,
// PayplaceAppleGooglePayPp overrides): their services and commerce accounts.

/// The provider's commerce accounts: IBAN's for PayplaceIban, the card's for PayplaceCard and Apple/Google
/// Pay (PayplaceIbanPp.cpp:27-45, PayplaceCardPp.cpp:323-341).
const PayplaceAccounts& getAccounts(const PayplaceSettings& settings, billing_api::PspId psp) noexcept;

/// The service an invoice uses (getPayinService): mtb_uah_invoice, payment_card_uah_hpp, and for Apple/Google
/// Pay applepay_uah_hpp on an Apple platform, else googlepay_uah_hpp (PayplaceAppleGooglePayPp.cpp:13-15).
billing_api::PayplaceService getPayinService(billing_api::PspId psp, const std::optional<std::string>& platform) noexcept;

/// The service a payout uses (getPayoutService): mtb_uah for IBAN, payment_card_uah for the card.
/// TODO(billing): Apple/Google Pay has no payout (PayplaceCardPp.cpp:319 "also implement for ApplePay/GooglePay"); kept.
billing_api::PayplaceService getPayoutService(billing_api::PspId psp) noexcept;

/// Whether the player's platform is Apple's: ios, macos, osx or "apple computer, inc.", exactly (today's
/// OsTypeTools::fromString, engine OsType.cpp:37-39, IOS or MacOS); anything else, missing included, is Google.
bool isApplePlatform(const std::optional<std::string>& platform) noexcept;

/// The provider of a deposit callback's payment-service and the payin key that signs it
/// (DepositAPI.cpp:1728-1754): std::nullopt for a service no deposit uses, or none (an unknown one).
std::optional<billing_api::PspId> getDepositPsp(const std::optional<billing_api::PayplaceService>& service) noexcept;

/// The provider of a payout callback's payout-service (WithdrawalAPI.cpp:2103-2127): std::nullopt for another,
/// or none.
std::optional<billing_api::PspId> getWithdrawalPsp(const std::optional<billing_api::PayplaceService>& service) noexcept;

} // namespace billing::psps::payplace
