#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/requests/InternalDepositWebhook.hpp"

#include <optional>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::house
{

// What the Internal provider's callback records (today's InternalPp::processDepositWebhook and its handler
// processInternalDepositWebhook, InternalPp.cpp:224-332, DepositAPI.cpp:1042-1109), once InternalIntegration
// has read its body.

/// Approves the deposit the body's `transaction_uuid` names: locks it, checks its order, credits the
/// requested amount, notifies the player.
std::optional<BillingFailure> recordDepositApproval(Billing& billing, const InternalDepositWebhook& webhook) noexcept;

} // namespace billing::psps::house
