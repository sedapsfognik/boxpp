#pragma once

#include "generated/cpp/enums/PayplayStatus.hpp"
#include "generated/cpp/enums/TransactionType.hpp"

#include <optional>

namespace billing::providers::payplay
{

// What a Payplay callback's status records (today's switches, PayplayPp.cpp:356-392 and 507-541).
// std::nullopt: a status that callback doesn't take (today's `default:` branch).

/// A deposit callback: COMPLETE approves, INIT and OPEN are in-flight rows; DECLINED and PENDING_WITHDRAWAL
/// are refused (a top-up has no decline: an abandoned one stays at its last row, bug 20).
std::optional<billing_api::TransactionType> depositRowType(billing_api::PayplayStatus status) noexcept;

/// A payout callback: COMPLETE pays out, DECLINED returns the money, PENDING_WITHDRAWAL queues; INIT and
/// OPEN are refused.
std::optional<billing_api::TransactionType> withdrawalRowType(billing_api::PayplayStatus status) noexcept;

} // namespace billing::providers::payplay
