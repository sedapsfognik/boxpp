// What each status of the Test provider's callbacks writes: the row type and today's balance reason
// (TestsPaymentProviderAPI.cpp:296-430, 468-603), and the wire numbers, which differ between the two callbacks.

#include "billing/providers/test/TestWebhookStatuses.hpp"

#include "generated/cpp/enums/TestDepositWebhookStatusConversions.hpp"
#include "generated/cpp/enums/TestWithdrawalWebhookStatusConversions.hpp"

#include <gtest/gtest.h>

namespace
{

using billing_api::TestDepositWebhookStatus;
using billing_api::TestWithdrawalWebhookStatus;
using billing_api::TransactionType;
using billing_api::UpdateBalanceReason;

TEST(TestWebhookStatuses, DepositStatusNumbers)
{
  EXPECT_EQ(boxpp::fromInt<TestDepositWebhookStatus>(1), TestDepositWebhookStatus::DepositWebhookApprove);
  EXPECT_EQ(boxpp::fromInt<TestDepositWebhookStatus>(2), TestDepositWebhookStatus::DepositWebhookDecline);
  EXPECT_EQ(boxpp::fromInt<TestDepositWebhookStatus>(3), TestDepositWebhookStatus::DepositWebhookQueue);
  EXPECT_FALSE(boxpp::fromInt<TestDepositWebhookStatus>(0).has_value());
  EXPECT_FALSE(boxpp::fromInt<TestDepositWebhookStatus>(4).has_value());
}

TEST(TestWebhookStatuses, WithdrawalStatusNumbers)
{
  EXPECT_EQ(boxpp::fromInt<TestWithdrawalWebhookStatus>(0), TestWithdrawalWebhookStatus::WithdrawalWebhookApprove);
  EXPECT_EQ(boxpp::fromInt<TestWithdrawalWebhookStatus>(1), TestWithdrawalWebhookStatus::WithdrawalWebhookDecline);
  EXPECT_EQ(boxpp::fromInt<TestWithdrawalWebhookStatus>(2), TestWithdrawalWebhookStatus::WithdrawalWebhookQueue);
  EXPECT_FALSE(boxpp::fromInt<TestWithdrawalWebhookStatus>(3).has_value());
}

TEST(TestWebhookStatuses, DepositRows)
{
  EXPECT_EQ(billing::providers::test::depositRowType(TestDepositWebhookStatus::DepositWebhookApprove),
            TransactionType::DepositWebhookApprovedByPaymentProvider);
  EXPECT_EQ(billing::providers::test::depositRowType(TestDepositWebhookStatus::DepositWebhookDecline),
            TransactionType::DepositWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(billing::providers::test::depositRowType(TestDepositWebhookStatus::DepositWebhookQueue), TransactionType::DepositWebhookQueuedByPaymentProvider);
  EXPECT_EQ(billing::providers::test::depositReason(TestDepositWebhookStatus::DepositWebhookApprove), UpdateBalanceReason::DepositApproveByPp);
  EXPECT_EQ(billing::providers::test::depositReason(TestDepositWebhookStatus::DepositWebhookDecline), UpdateBalanceReason::DepositDeclineByPp);
  EXPECT_EQ(billing::providers::test::depositReason(TestDepositWebhookStatus::DepositWebhookQueue), UpdateBalanceReason::DepositQueueByPp);
}

TEST(TestWebhookStatuses, WithdrawalRows)
{
  EXPECT_EQ(billing::providers::test::withdrawalRowType(TestWithdrawalWebhookStatus::WithdrawalWebhookApprove),
            TransactionType::WithdrawalWebhookApprovedByPaymentProvider);
  EXPECT_EQ(billing::providers::test::withdrawalRowType(TestWithdrawalWebhookStatus::WithdrawalWebhookDecline),
            TransactionType::WithdrawalWebhookDeclinedByPaymentProvider);
  EXPECT_EQ(billing::providers::test::withdrawalRowType(TestWithdrawalWebhookStatus::WithdrawalWebhookQueue),
            TransactionType::WithdrawalWebhookQueuedByPaymentProvider);
  EXPECT_EQ(billing::providers::test::withdrawalReason(TestWithdrawalWebhookStatus::WithdrawalWebhookApprove), UpdateBalanceReason::WithdrawalApproveByPp);
  EXPECT_EQ(billing::providers::test::withdrawalReason(TestWithdrawalWebhookStatus::WithdrawalWebhookDecline),
            UpdateBalanceReason::WithdrawalWebhookDeclineByPp);
  EXPECT_EQ(billing::providers::test::withdrawalReason(TestWithdrawalWebhookStatus::WithdrawalWebhookQueue), UpdateBalanceReason::WithdrawalWebhookQueueByPp);
}

} // namespace
