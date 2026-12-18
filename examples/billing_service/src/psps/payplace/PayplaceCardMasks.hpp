#pragma once

#include <string>

#include <string_view>

namespace billing::psps::payplace
{

// Card masks and IBAN masks as today's engine utilities write and compare them (games/engine
// utils/Util.cpp:130-211): a card as "<first 6>+<last 4>", an IBAN as "<first 8>+<last 4>".

/// Payplace's mask ("512381******0000") as billing stores it: every run of '*' becomes '+', then the first
/// six digits are kept before the '+' ("512381+0000"). A mask that doesn't start with 6 digits and a '+' is
/// returned as the replacement made it (PayplacePp.cpp:843, Util.cpp:156-166).
std::string getNormalizedCardMask(std::string_view payplaceMask) noexcept;

/// The digits before a mask's '+' (all of it without one), and after it (empty without one).
std::string_view getMaskPrefix(std::string_view mask) noexcept;
std::string_view getMaskSuffix(std::string_view mask) noexcept;

/// Whether a stored mask matches a card's prefix and suffix (today's cardMaskMatchesPrefixSuffix,
/// Util.cpp:168-203): a stored mask with a '*' or without a '+' never matches; an empty side matches anything.
bool cardMaskMatches(std::string_view storedMask, std::string_view prefix, std::string_view suffix) noexcept;

/// Whether a stored mask is a full card number's (today's cardMaskMatchesCardNumber, Util.cpp:205-211).
bool cardMaskMatchesCardNumber(std::string_view storedMask, std::string_view cardNumber) noexcept;

/// An IBAN's mask (today's getMaskIban, Util.cpp:130-149): spaces removed, the first 8 characters, '+', the last
/// 4; a shorter IBAN is returned without its spaces.
std::string getMaskedIban(std::string_view iban) noexcept;

/// A full card number masked for storing or logging: its first 6 and last 4 digits, '*' between.
/// TODO(billing): review — changed from today: today's payout request, full PAN included, is stored on the
/// row (bug B20); billing masks it. Today: PayplacePp.cpp:1435,1576.
std::string getMaskedCardNumber(std::string_view cardNumber) noexcept;

} // namespace billing::psps::payplace
