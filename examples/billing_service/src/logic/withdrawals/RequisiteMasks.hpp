#pragma once

#include <string>

namespace billing::withdrawals
{

// Matching a withdrawal's card or IBAN against stored masks (today's engine/game/utils/Util.cpp:130-211),
// for the requisite check of the Payplace payouts.

/// An IBAN without spaces as first 8 + "+" + last 4; shorter than 12 characters, the IBAN without spaces.
std::string getMaskIban(const std::string& iban) noexcept;

/// Whether a stored account (a full IBAN or a legacy mask) and an IBAN mask the same.
bool ibanMaskMatchesIban(const std::string& getStoredAccount, const std::string& iban) noexcept;

/// Whether a stored card mask ("535838+6605", "5358+6605") matches a card's prefix and suffix: never
/// for a mask with '*' or without '+', or with both sides empty.
bool cardMaskMatchesPrefixSuffix(const std::string& storedMask, const std::string& prefix, const std::string& suffix) noexcept;

/// The same with the whole card number as both prefix and suffix.
bool cardMaskMatchesCardNumber(const std::string& storedMask, const std::string& cardNumber) noexcept;

} // namespace billing::withdrawals
