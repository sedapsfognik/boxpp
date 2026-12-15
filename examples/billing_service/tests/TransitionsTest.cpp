// The withdrawal state machine's gate (today's isTransitionAllowed and isPrmFinalApprovalAllowedFromPrevious,
// WithdrawalAPI.cpp:300-330, 2859-2950).

#include "billing/withdrawals/Transitions.hpp"

#include "billing/core/ExpectValid.hpp"
#include "generated/cpp/models/storage/PaymentTransactionDataValidator.hpp"

#include <chrono>

#include <boxpp/Fatal.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <gtest/gtest.h>

namespace
{

using billing::withdrawals::checkTransition;
using billing::withdrawals::isPrmFinalApprovalAllowedFromPrevious;
using billing::withdrawals::isTransitionAllowed;
using billing_api::TransactionType;

const std::string terminalEnvelope = R"({"entries":[],"stage":"risk_manager_review","action":"REJECTED","source":"support_bot","terminal":true})";

bool allowed(TransactionType newType, TransactionType previous)
{
  const billing::Outcome<bool> answer = isTransitionAllowed(newType, previous, std::nullopt);
  return answer.value.value_or(false);
}

PaymentTransactionData rowOf(TransactionType type)
{
  const std::optional<billing_api::PaymentTransactionRowId> id = billing_api::PaymentTransactionRowId::create(7).value;
  const std::optional<billing_api::PlayerId> player            = billing_api::PlayerId::create(42).value;
  const std::optional<billing_api::Cents> amount               = billing_api::Cents::create(1000).value;
  const std::optional<billing_api::CentsOrZero> zero           = billing_api::CentsOrZero::create(0).value;
  if (!id || !player || !amount || !zero)
  {
    boxpp::fatal("test values refused");
  }
  return billing::expectValid(PaymentTransactionDataValidator::create(PaymentTransactionData::Fields{
                                .id            = *id,
                                .uuid          = boxpp::generateUuid(),
                                .player_id     = *player,
                                .type_id       = type,
                                .money_type_id = billing_api::MoneyType::RealMoney,
                                .currency_id   = billing_api::Currency::USD,
                                .amount        = *amount,
                                .fee           = *zero,
                                .country_tax   = *zero,
                                .psp_id        = billing_api::PspId::Internal,
                                .created_at    = std::chrono::system_clock::now(),
                              }),
                              "PaymentTransactionData");
}

} // namespace

TEST(TransitionsTest, PrmOutcomeAfterThePlayersRequest)
{
  EXPECT_TRUE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalRequestedByPlayer, std::nullopt));
  EXPECT_FALSE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalApprovedByRiskManager, std::nullopt));
  EXPECT_FALSE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalApprovedByPrm, std::nullopt));
  EXPECT_FALSE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalCancelledByPlayer, std::nullopt));
  // Kept bug B4: after a failed conversion the money was already returned.
  EXPECT_TRUE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed, std::nullopt));
  EXPECT_TRUE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalConversionFromPaymentProviderCurrencyFailed, std::nullopt));
}

TEST(TransitionsTest, LegacyRiskOutcomesUnlessTerminal)
{
  EXPECT_TRUE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalRejectedByRiskManager, std::nullopt));
  EXPECT_TRUE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalCancelledByRiskManager, std::string(R"({"terminal":false})")));
  EXPECT_FALSE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalRejectedByRiskManager, terminalEnvelope));
  EXPECT_FALSE(isPrmFinalApprovalAllowedFromPrevious(TransactionType::WithdrawalCancelledByRiskManager, terminalEnvelope));
}

TEST(TransitionsTest, WithdrawalChain)
{
  EXPECT_TRUE(allowed(TransactionType::WithdrawalRequestedByPlayer, TransactionType::Invalid));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalRequestedByPlayerFailed, TransactionType::WithdrawalRequestedByPlayer));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalApprovedByPrm, TransactionType::WithdrawalRequestedByPlayer));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalDeclinedByPrm, TransactionType::WithdrawalRequestedByPlayer));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalCancelledByPrm, TransactionType::WithdrawalRequestedByPlayer));
  EXPECT_FALSE(allowed(TransactionType::WithdrawalApprovedByPrm, TransactionType::WithdrawalApprovedByPrm));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalCancelledByPlayer, TransactionType::WithdrawalRequestedByPlayer));
  EXPECT_FALSE(allowed(TransactionType::WithdrawalCancelledByPlayer, TransactionType::WithdrawalApprovedByPrm));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalApprovedByRiskManager, TransactionType::WithdrawalRequestedByPlayer));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalRequestApprovedByPaymentProvider, TransactionType::WithdrawalApprovedByPrm));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalRequestDeclinedByPaymentProvider, TransactionType::WithdrawalApprovedByRiskManager));
  EXPECT_FALSE(allowed(TransactionType::WithdrawalRequestApprovedByPaymentProvider, TransactionType::WithdrawalRequestedByPlayer));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalWebhookApprovedByPaymentProvider, TransactionType::WithdrawalRequestApprovedByPaymentProvider));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalWebhookQueuedByPaymentProvider, TransactionType::WithdrawalWebhookQueuedByPaymentProvider));
  EXPECT_TRUE(allowed(TransactionType::WithdrawalRequestApprovalPeriodExpired, TransactionType::WithdrawalWebhookQueuedByPaymentProvider));
  EXPECT_FALSE(allowed(TransactionType::WithdrawalWebhookDeclinedByPaymentProvider, TransactionType::WithdrawalApprovedByPrm));
}

TEST(TransitionsTest, DepositChain)
{
  EXPECT_TRUE(allowed(TransactionType::DepositRequestedByPlayer, TransactionType::Invalid));
  EXPECT_TRUE(allowed(TransactionType::DepositLinkGeneratedByPaymentProvider, TransactionType::DepositRequestedByPlayer));
  EXPECT_FALSE(allowed(TransactionType::DepositLinkGeneratedByPaymentProvider, TransactionType::DepositLinkGeneratedByPaymentProvider));
  EXPECT_TRUE(allowed(TransactionType::DepositWebhookApprovedByPaymentProvider, TransactionType::DepositWebhookQueuedByPaymentProvider));
  EXPECT_FALSE(allowed(TransactionType::DepositWebhookApprovedByPaymentProvider, TransactionType::DepositRequestedByPlayer));
}

TEST(TransitionsTest, TypesWithoutARuleAreRefused)
{
  // Kept bug B24: today's switch has no rule for these and throws.
  const billing::Outcome<bool> expired =
    isTransitionAllowed(TransactionType::WithdrawalWebhookExpiredByPaymentProvider, TransactionType::WithdrawalRequestApprovedByPaymentProvider, std::nullopt);
  ASSERT_FALSE(expired.ok());
  EXPECT_EQ(expired.failure->code(), std::optional<std::string>("IncorrectNewTransactionTypeId"));
  EXPECT_EQ(expired.failure->description(), "incorrect new transaction type id: 55");
  EXPECT_FALSE(
    isTransitionAllowed(TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed, TransactionType::WithdrawalApprovedByPrm, std::nullopt).ok());
}

TEST(TransitionsTest, CheckOnTheLatestRow)
{
  EXPECT_FALSE(checkTransition(TransactionType::WithdrawalApprovedByPrm, rowOf(TransactionType::WithdrawalRequestedByPlayer)).has_value());
  const std::optional<BillingFailure> twice = checkTransition(TransactionType::WithdrawalApprovedByPrm, rowOf(TransactionType::WithdrawalApprovedByPrm));
  ASSERT_TRUE(twice.has_value());
  EXPECT_EQ(twice->code(), std::optional<std::string>("IncorrectPreviousTransactionTypeId"));
  EXPECT_EQ(twice->description(), "inappropriate previous transaction type state id: 11");
  const std::optional<BillingFailure> none = checkTransition(TransactionType::WithdrawalCancelledByPlayer, std::nullopt);
  ASSERT_TRUE(none.has_value());
  EXPECT_EQ(none->description(), "inappropriate previous transaction type state id: 0");
}
