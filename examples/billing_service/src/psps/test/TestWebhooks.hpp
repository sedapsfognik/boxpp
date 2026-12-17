#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/models/requests/TestDepositWebhook.hpp"
#include "generated/cpp/models/requests/TestWithdrawalWebhook.hpp"

#include <optional>

class BillingService;

namespace billing::psps::test
{

// What the Test provider's callbacks (TestsPspAPI.cpp:255-611) record, once TestIntegration has read their
// body. Each locks the payment, checks today's transition rule, appends the status row with its balance effect
// and posts it.

/// A deposit's approval, decline or queueing, the payment found by its row id.
std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing, const TestDepositWebhook& body) noexcept;

/// A withdrawal's payout, decline or queueing, the payment found by its uuid.
std::optional<boxpp::ServiceError> recordWithdrawalCallback(BillingService& billing, const TestWithdrawalWebhook& body) noexcept;

} // namespace billing::psps::test
