#pragma once

#include "generated/cpp/enums/TestDepositWebhookStatus.hpp"
#include "generated/cpp/enums/TestWithdrawalWebhookStatus.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"

namespace billing::psps::test
{

// What each status of the Test provider's callbacks writes (TestsPspAPI.cpp:296-430, 468-603):
// the row's type and the balance reason today's code booked it under.

billing_api::TransactionType getDepositRowType(billing_api::TestDepositWebhookStatus status) noexcept;

/// DepositApproveByPp credits; DepositDeclineByPp and DepositQueueByPp are state only.
billing_api::UpdateBalanceReason getDepositReason(billing_api::TestDepositWebhookStatus status) noexcept;

billing_api::TransactionType getWithdrawalRowType(billing_api::TestWithdrawalWebhookStatus status) noexcept;

/// WithdrawalApproveByPp pays out, WithdrawalWebhookDeclineByPp returns the money, WithdrawalWebhookQueueByPp
/// is state only.
billing_api::UpdateBalanceReason getWithdrawalReason(billing_api::TestWithdrawalWebhookStatus status) noexcept;

} // namespace billing::psps::test
