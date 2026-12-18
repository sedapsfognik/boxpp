#pragma once

#include "generated/cpp/models/psps/PayplaceInvoiceAttributes.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <string_view>

namespace billing::psps::payplace
{

// Payplace's amounts: "%.2f" strings of major units in billing's requests, JSON numbers of major units in
// its answers and callbacks, decimal strings in a payout's parts (payplace.md N5). Minor units inside.

/// A request's amount: "%.2f" of cents / 100 (PayplacePp.cpp:1472-1473, 1548-1549).
std::string getAmountText(std::int64_t cents) noexcept;

/// An answer's amount in minor units as today reads it: the number as an int64 first (a fraction is cut:
/// 1234.5 → 1234), then × 100. TODO(billing): fractional hryvnias are lost on credit, fee and decline rows
/// (bug B2); kept. Today: PayplacePp.cpp:753-756,771,1124; PayplaceCardPp.cpp:160-162,181,214.
/// std::nullopt for a number no int64 of cents holds.
std::optional<std::int64_t> getWholeMajorCents(double major) noexcept;

/// What was paid: processed_amount when it is there and not null, else amount, else 0 (PayplacePp.cpp:752-756).
std::optional<std::int64_t> getPaidCents(const PayplaceInvoiceAttributes& attributes) noexcept;

/// The invoice's amount alone, 0 when absent (the pre-auth job's declines, PayplaceCardPp.cpp:213-215).
std::optional<std::int64_t> getInvoiceCents(const PayplaceInvoiceAttributes& attributes) noexcept;

/// Payplace's fee, 0 when absent or null. TODO(billing): review — changed from today: a null fee threw
/// (value() on null, bug B17) and answered 500. Today: PayplacePp.cpp:771.
std::optional<std::int64_t> getFeeCents(const PayplaceInvoiceAttributes& attributes) noexcept;

/// A payout part's decimal text in minor units, the fraction cut to 2 places (today's
/// parseMoneyFromDoubleString(text, 2), engine money/Utils.cpp:33-77). std::nullopt for text that isn't
/// digits with an optional fraction. TODO(billing): today std::stoll accepts a sign, spaces and trailing
/// garbage and throws on the rest (500); here such text is refused.
std::optional<std::int64_t> getCentsOfDecimalText(std::string_view text) noexcept;

} // namespace billing::psps::payplace
