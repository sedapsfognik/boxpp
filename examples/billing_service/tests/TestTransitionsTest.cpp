// The Test provider's transition rule (today's isTransitionAllowed, WithdrawalAPI.cpp:2859-2950, for the
// statuses its callbacks write) and its refusal text.

#include "billing/providers/test/TestTransitions.hpp"

#include <gtest/gtest.h>

namespace
{

using billing::providers::test::refusedTransitionText;
using billing::providers::test::transitionAllowed;
using billing_api::TransactionType;

TEST(TestTransitions, DepositCallbackFollowsLinkOrQueue)
{
  for (const TransactionType next : {TransactionType::DepositWebhookApprovedByPaymentProvider,
                                     TransactionType::DepositWebhookDeclinedByPaymentProvider,
                                     TransactionType::DepositWebhookQueuedByPaymentProvider})
  {
    EXPECT_TRUE(transitionAllowed(next, TransactionType::DepositLinkGeneratedByPaymentProvider));
    EXPECT_TRUE(transitionAllowed(next, TransactionType::DepositWebhookQueuedByPaymentProvider));
    EXPECT_FALSE(transitionAllowed(next, TransactionType::DepositRequestedByPlayer));
    EXPECT_FALSE(transitionAllowed(next, TransactionType::DepositWebhookApprovedByPaymentProvider));
    EXPECT_FALSE(transitionAllowed(next, TransactionType::DepositWebhookDeclinedByPaymentProvider));
    EXPECT_FALSE(transitionAllowed(next, std::nullopt));
  }
}

TEST(TestTransitions, WithdrawalCallbackFollowsProviderApprovalOrQueue)
{
  for (const TransactionType next : {TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
                                     TransactionType::WithdrawalWebhookDeclinedByPaymentProvider,
                                     TransactionType::WithdrawalWebhookQueuedByPaymentProvider,
                                     TransactionType::WithdrawalRequestApprovalPeriodExpired})
  {
    EXPECT_TRUE(transitionAllowed(next, TransactionType::WithdrawalRequestApprovedByPaymentProvider));
    EXPECT_TRUE(transitionAllowed(next, TransactionType::WithdrawalWebhookQueuedByPaymentProvider));
    EXPECT_FALSE(transitionAllowed(next, TransactionType::WithdrawalRequestedByPlayer));
    EXPECT_FALSE(transitionAllowed(next, TransactionType::WithdrawalApprovedByPrm));
    EXPECT_FALSE(transitionAllowed(next, TransactionType::WithdrawalWebhookApprovedByPaymentProvider));
    EXPECT_FALSE(transitionAllowed(next, TransactionType::WithdrawalRequestDeclinedByPaymentProvider));
    EXPECT_FALSE(transitionAllowed(next, std::nullopt));
  }
}

TEST(TestTransitions, OtherStatusesAreRefused)
{
  EXPECT_FALSE(transitionAllowed(TransactionType::WithdrawalApprovedByPrm, TransactionType::WithdrawalRequestedByPlayer));
  EXPECT_FALSE(transitionAllowed(TransactionType::DepositLinkExpired, TransactionType::DepositLinkGeneratedByPaymentProvider));
}

TEST(TestTransitions, RefusalNamesThePreviousStatusNumber)
{
  EXPECT_EQ(refusedTransitionText(TransactionType::WithdrawalApprovedByPrm), "inappropriate previous transaction type state id: 11");
  EXPECT_EQ(refusedTransitionText(TransactionType::DepositWebhookApprovedByPaymentProvider), "inappropriate previous transaction type state id: 5");
  EXPECT_EQ(refusedTransitionText(std::nullopt), "inappropriate previous transaction type state id: 0");
}

} // namespace
