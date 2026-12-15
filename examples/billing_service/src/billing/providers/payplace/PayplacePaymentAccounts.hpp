#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/providers/PayplaceInvoiceAttributes.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <optional>
#include <string>

#include <string_view>

namespace billing::providers::payplace
{

// The account an approved Payplace deposit came from, saved as the player's payment method so a withdrawal
// can go back to it (today's saveApprovedPaymentMethod, PayplacePp.cpp:828-922; payplace.md §4.4, N14).

/// Saves the card mask (PayplaceCard) or the full IBAN (PayplaceIban) of an approved deposit, and the other
/// provider's account KYC links to it (the IBAN of the card's KYC row, the card of the IBAN's). Apple/Google Pay
/// saves nothing. What can't be read is logged and skipped, as today.
/// TODO(billing): review — changed from today: today every error is swallowed and logged; here a failed save
/// fails the webhook (a failed statement ends PostgreSQL's transaction), which Payplace sends again.
std::optional<BillingFailure>
saveApprovedAccount(BillingTx& tx, billing_api::PspId provider, const billing_api::PlayerId& player, const PayplaceInvoiceAttributes& attributes) noexcept;

/// The card account to store for Payplace's mask: normalizedCardMask, except that a full card number (no '*'
/// in what Payplace sent) is cut to its first 6 and last 4 digits. TODO(billing): review — changed from today:
/// today the mask is stored as Payplace sends it; billing never stores a full card number.
std::string cardAccountOf(std::string_view payplaceMask) noexcept;

/// Whether text is an IBAN as today accepts it: "UA" and digits (regex UA\d+), 12 characters or more.
bool isUkrainianIban(std::string_view iban) noexcept;

} // namespace billing::providers::payplace
