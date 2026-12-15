#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/requests/TestDepositWebhook.hpp"
#include "generated/cpp/models/requests/TestWithdrawalWebhook.hpp"

#include <optional>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::test
{

// The Test provider's callbacks (TestsPspAPI.cpp:255-611), called by the admin handlers
// src/HttpAdminPostTestDepositWebhook.cpp and src/HttpAdminPostTestWithdrawalWebhook.cpp. Each locks the
// payment, checks today's transition rule, appends the status row with its balance effect and posts it.

/// A deposit's approval, decline or queueing, the payment found by its row id.
std::optional<BillingFailure> depositWebhook(Billing& billing, const TestDepositWebhook& body) noexcept;

/// A withdrawal's payout, decline or queueing, the payment found by its uuid.
std::optional<BillingFailure> withdrawalWebhook(Billing& billing, const TestWithdrawalWebhook& body) noexcept;

} // namespace billing::psps::test
