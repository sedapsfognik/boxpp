#pragma once

#include <cstdint>
#include <string>

namespace billing::providers::house
{

// What the Internal provider's payout keeps as its request (InternalPp.cpp:33-34, 92-108): the
// parameters an operator pays the card by, outside billing.

/// The card number as the player typed it, without its spaces.
std::string cardWithoutSpaces(const std::string& cardNumber) noexcept;

/// A card number as its first six and last four characters joined by `+` (CardMask's form); a text too
/// short to keep anything hidden is all `*`.
std::string maskedCard(const std::string& cardNumber) noexcept;

/// The payout's parameters as today's code stores them: a one-element JSON array (json_t{params}) of
/// {"amount": whole hryvnias, "currency": "UAH", "details[card]": the card, "method": "card",
/// "paymentNo": the payment's uuid}.
std::string payoutRequestText(std::int64_t uahCents, const std::string& cardNumber, const std::string& paymentUuid) noexcept;

} // namespace billing::providers::house
