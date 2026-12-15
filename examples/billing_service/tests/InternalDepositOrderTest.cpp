// The order of an Internal deposit's statuses (today's InternalPp::isTrueDepositStatusOrder,
// InternalPp.cpp:346-359) and its refusal text.

#include "billing/psps/house/InternalDepositOrder.hpp"

#include <gtest/gtest.h>

namespace
{

using billing::psps::house::depositOrderAllowed;
using billing::psps::house::depositOrderRefusal;
using billing_api::TransactionType;

TEST(InternalDepositOrder, RequestedAlways)
{
  EXPECT_TRUE(depositOrderAllowed(TransactionType::DepositWebhookApprovedByPaymentProvider, TransactionType::DepositRequestedByPlayer));
  EXPECT_TRUE(depositOrderAllowed(TransactionType::DepositWebhookDeclinedByPaymentProvider, TransactionType::DepositRequestedByPlayer));
}

TEST(InternalDepositOrder, LinkOnlyAfterRequested)
{
  EXPECT_TRUE(depositOrderAllowed(TransactionType::DepositRequestedByPlayer, TransactionType::DepositLinkGeneratedByPaymentProvider));
  EXPECT_FALSE(depositOrderAllowed(TransactionType::DepositLinkGeneratedByPaymentProvider, TransactionType::DepositLinkGeneratedByPaymentProvider));
  EXPECT_FALSE(depositOrderAllowed(TransactionType::DepositRequestedByPlayerFailed, TransactionType::DepositLinkGeneratedByPaymentProvider));
}

TEST(InternalDepositOrder, ApprovalOnlyAfterLink)
{
  EXPECT_TRUE(depositOrderAllowed(TransactionType::DepositLinkGeneratedByPaymentProvider, TransactionType::DepositWebhookApprovedByPaymentProvider));
  EXPECT_FALSE(depositOrderAllowed(TransactionType::DepositRequestedByPlayer, TransactionType::DepositWebhookApprovedByPaymentProvider));
  EXPECT_FALSE(depositOrderAllowed(TransactionType::DepositWebhookApprovedByPaymentProvider, TransactionType::DepositWebhookApprovedByPaymentProvider));
}

TEST(InternalDepositOrder, NothingElse)
{
  EXPECT_FALSE(depositOrderAllowed(TransactionType::DepositLinkGeneratedByPaymentProvider, TransactionType::DepositWebhookDeclinedByPaymentProvider));
  EXPECT_FALSE(depositOrderAllowed(TransactionType::DepositLinkGeneratedByPaymentProvider, TransactionType::DepositWebhookQueuedByPaymentProvider));
}

TEST(InternalDepositOrder, RefusalText)
{
  const boxpp::ValueResult<boxpp::Uuid> uuid = boxpp::Uuid::create(std::string("550e8400-e29b-41d4-a716-446655440000"));
  ASSERT_TRUE(uuid.value.has_value());
  EXPECT_EQ(depositOrderRefusal(TransactionType::DepositRequestedByPlayer, TransactionType::DepositWebhookApprovedByPaymentProvider, *uuid.value),
            "incorrect transaction order from DepositRequestedByPlayer to DepositWebhookApprovedByPaymentProvider: 550e8400-e29b-41d4-a716-446655440000");
}

} // namespace
