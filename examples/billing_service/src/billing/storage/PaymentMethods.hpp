#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/storage/KycCardData.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodData.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodData.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PlayerPaymentMethodId.hpp"

#include <optional>
#include <vector>

namespace billing::storage
{

// player_payment_method and kyc_aml_card: what players paid with, and the cards and IBANs KYC verified.

Outcome<std::optional<PlayerPaymentMethodData>> paymentMethod(BillingTx& tx, const billing_api::PlayerPaymentMethodId& id) noexcept;

/// A player's methods, oldest first.
Outcome<std::vector<PlayerPaymentMethodData>> paymentMethods(BillingTx& tx, const billing_api::PlayerId& player) noexcept;

/// Today's savePaymentMethod: the method with this player, provider and account if there is one, else
/// a new one. TODO(billing): today it swallows every error and returns nothing (PPM:171-204); here an
/// error is the caller's to answer.
Outcome<PlayerPaymentMethodData> savePaymentMethod(BillingTx& tx, const NewPlayerPaymentMethodData& method) noexcept;

/// Internal's variant: keyed on the method's data instead of its account (IntPp:265-296).
Outcome<PlayerPaymentMethodData> savePaymentMethodByData(BillingTx& tx, const NewPlayerPaymentMethodData& method) noexcept;

/// The player's verified cards and IBANs (kyc_aml_card, live rows), oldest first. TODO(billing): today's
/// queries don't filter archived or rejected verifications either; kept.
Outcome<std::vector<KycCardData>> kycCards(BillingTx& tx, const billing_api::PlayerId& player) noexcept;

/// Records a verification (Payplace links an approved deposit's card or IBAN to KYC).
std::optional<BillingFailure> saveKycCard(BillingTx& tx, const KycCardData& card) noexcept;

} // namespace billing::storage
