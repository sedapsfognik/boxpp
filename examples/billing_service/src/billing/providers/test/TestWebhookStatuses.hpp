#pragma once

#include "generated/cpp/enums/TestDepositWebhookStatus.hpp"
#include "generated/cpp/enums/TestWithdrawalWebhookStatus.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"

namespace billing::providers::test
{

// What each status of the Test provider's callbacks writes (TestsPaymentProviderAPI.cpp:296-430, 468-603):
// the row's type and the balance reason today's code booked it under.

billing_api::TransactionType depositRowType(billing_api::TestDepositWebhookStatus status) noexcept;

/// DepositApproveByPp credits; DepositDeclineByPp and DepositQueueByPp are state only.
billing_api::UpdateBalanceReason depositReason(billing_api::TestDepositWebhookStatus status) noexcept;

billing_api::TransactionType withdrawalRowType(billing_api::TestWithdrawalWebhookStatus status) noexcept;

/// WithdrawalApproveByPp pays out, WithdrawalWebhookDeclineByPp returns the money, WithdrawalWebhookQueueByPp
/// is state only.
billing_api::UpdateBalanceReason withdrawalReason(billing_api::TestWithdrawalWebhookStatus status) noexcept;

} // namespace billing::providers::test
