#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/CardValidated.hpp"
#include "generated/cpp/models/requests/CardValidation.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <optional>
#include <string>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::accounts
{

/// A 16-digit card number's mask, first 6 + "+" + last 4; std::nullopt for any other card number (DA:911-922).
std::optional<std::string> cardMaskOf(const std::string& cardNumber) noexcept;

/// Today's POST /public/validate_card (validateCardNumber, DA:889-984): GumBallPay only, a 16-digit card; when KYC
/// already has the card's mask for the player, when it was verified (the oldest), else now (microseconds since
/// the epoch, as today).
Outcome<CardValidated> validateCard(Billing& billing, const billing_api::PlayerId& player, const CardValidation& validation) noexcept;

} // namespace billing::accounts
