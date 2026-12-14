#pragma once

#include "generated/cpp/enums/InsideExStatus.hpp"
#include "generated/cpp/enums/TransactionType.hpp"

#include <optional>

namespace billing::providers::insideex
{

// What an InsideEx callback's status records (today's switches, InsideExPp.cpp:378-434 and 533-573).
// std::nullopt: a status that callback doesn't take (today's `default:` branch).

/// A deposit callback: PAID approves, CANCELED declines, PENDING / PROCESSING / DISPUTE / EXPIRED are
/// in-flight rows; CONFIRMED (a payout's success) is refused.
std::optional<billing_api::TransactionType> depositRowType(billing_api::InsideExStatus status) noexcept;

/// A payout callback: CONFIRMED pays out, CANCELED returns the money, PENDING queues, EXPIRED writes a
/// DepositLinkExpired row (bug B6, kept); PROCESSING, PAID and DISPUTE are refused.
std::optional<billing_api::TransactionType> withdrawalRowType(billing_api::InsideExStatus status) noexcept;

} // namespace billing::providers::insideex
