#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <string_view>

namespace billing::money
{

// Amounts between minor units and the providers' text, the way today's code converts them (each
// provider's notes say which one it uses). Money is integer minor units everywhere else.

/// "%.2f" of cents / 100.0: "10.29". Today's `ik_am`, Payplace's, Payplay's amounts.
std::string getDecimalText(std::int64_t cents) noexcept;

/// Whole major units, rounded up: 1001 cents → 11 (Kvitum, P2Pay, Interkassa: whole hryvnias).
std::int64_t getWholeUnitsRoundedUp(std::int64_t cents) noexcept;

/// A provider's decimal text in minor units the way today's code reads it: (int64)(double(text) * 100),
/// which truncates ("10.29" → 1028 on most platforms). TODO(billing): truncation loses a cent (bugs noted
/// per provider); kept so amounts match today's. std::nullopt when the text isn't a number.
std::optional<std::int64_t> getCentsTruncated(std::string_view text) noexcept;

/// The same text rounded to the nearest cent, for where today's code rounds (std::lrint).
std::optional<std::int64_t> getCentsRounded(std::string_view text) noexcept;

/// A JSON number (a provider's amount in major units) in minor units, rounded (std::lrint(x * 100)).
std::int64_t getCentsOfMajor(double major) noexcept;

} // namespace billing::money
