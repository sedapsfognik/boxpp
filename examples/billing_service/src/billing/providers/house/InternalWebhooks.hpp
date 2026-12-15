#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/requests/InternalDepositWebhook.hpp"

#include <optional>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::house
{

// The Internal provider's callback (today's InternalPp::processDepositWebhook and its handler
// processInternalDepositWebhook, InternalPp.cpp:224-332, DepositAPI.cpp:1042-1109), called by
// src/HttpAdminPostInternalDepositWebhook.cpp.

/// Approves the deposit the body's `transaction_uuid` names: locks it, checks its order, credits the
/// requested amount, notifies the player.
std::optional<BillingFailure> depositWebhook(Billing& billing, const InternalDepositWebhook& webhook) noexcept;

} // namespace billing::providers::house
