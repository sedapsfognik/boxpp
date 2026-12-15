#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::gumballpay
{

/// One round of today's GumBallPay deposit poller (startCheckingDepositStatuses, GumBallPayPp.cpp:518-802):
/// every GumBallPay deposit whose latest row is its link either expires (older than
/// time_allowed_to_use_deposit_link_ms) or has its order status asked, and an approved, declined, errored or
/// filtered order writes its row (an approval credits Paynet's amount, converted to the base currency).
///
/// TODO(billing): not scheduled, as today: the poller is never started (its call was removed in 67625019,
/// bug #1), so nothing calls this. To turn it on, a chron job every check_deposit_frequency_ms would call it
/// (with chron's one-instance rule, which also answers bug #17: today nothing stops two instances polling).
/// TODO(billing): a link is expired without asking Paynet first (bug #10): a payment made after the window is
/// lost; kept.
/// TODO(billing): the first failure stops the round (today a throw inside the loop, bug #12): one bad order
/// blocks every later one until it expires; kept.
std::optional<BillingFailure> checkPendingDeposits(Billing& billing) noexcept;

} // namespace billing::providers::gumballpay
