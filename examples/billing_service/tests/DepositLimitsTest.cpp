// The deposit limit arithmetic of today's checkLimits for DepositRequestByPlayer (BC:2708-2775, 3276-3394;
// docs/source-notes/00-core-deposit-flow.md §5.4) and the global limits' usage (BS:252-285).

#include "logic/deposits/DepositLimits.hpp"

#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/MoneyConfigValidator.hpp"
#include "generated/cpp/models/account/LimitCheckAnswerValidator.hpp"
#include "generated/cpp/models/settings/GlobalLimitSettingsValidator.hpp"
#include "generated/cpp/models/storage/GlobalLimitUsageDataValidator.hpp"
#include "generated/cpp/models/storage/PaymentTransactionDataValidator.hpp"
#include "generated/cpp/models/storage/PspHintsDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/deposits/CentsValues.hpp"
#include "logic/deposits/GlobalLimitUsage.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

using billing::deposits::decideDepositLimits;
using billing::deposits::getAccountLimit;
using billing::deposits::getGlobalDepositLimit;
using billing::deposits::getGlobalLimitUsage;
using billing::deposits::getPspLimit;
using billing::deposits::getRefusalText;
using billing::deposits::getTrafficMinimumLimit;
using billing::deposits::isCriticalFailure;
using billing_api::LimitCheckResult;
using billing_api::TransactionType;

Funds usd(std::int64_t amount)
{
  const std::optional<billing_api::PositiveCents> positive = billing_api::PositiveCents::create(amount).value;
  if (!positive)
  {
    boxpp::fatal("a test amount isn't positive");
  }

  return billing::expectValid(FundsValidator::create({
                                .money_type_id = billing_api::MoneyType::RealMoney,
                                .currency_id   = billing_api::Currency::USD,
                                .amount        = *positive,
                              }),
                              "Funds");
}

PspHintsData bounds(std::int64_t minimum, std::int64_t maximum)
{
  return billing::expectValid(PspHintsDataValidator::create({
                                .psp_id             = billing_api::PspId::Payplay,
                                .currency_id        = billing_api::Currency::USD,
                                .min_deposit        = billing::deposits::getNonNegativeCents(minimum),
                                .max_deposit        = billing::deposits::getNonNegativeCents(maximum),
                                .default_deposit    = billing::deposits::getNonNegativeCents(0),
                                .deposit_hints      = {},
                                .withdrawal_steps   = {},
                                .max_withdrawal     = billing::deposits::getNonNegativeCents(0),
                                .default_withdrawal = billing::deposits::getNonNegativeCents(0),
                                .withdrawal_hints   = {},
                              }),
                              "PspHintsData");
}

LimitCheckAnswer getAccount(LimitCheckResult result, std::int64_t allowed)
{
  return billing::expectValid(LimitCheckAnswerValidator::create({
                                .result  = result,
                                .allowed = billing::deposits::getNonNegativeCents(allowed),
                              }),
                              "LimitCheckAnswer");
}

GlobalLimitSettings limits(std::optional<std::int64_t> daily, std::optional<std::int64_t> weekly, std::optional<std::int64_t> monthly)
{
  return billing::expectValid(GlobalLimitSettingsValidator::create({
                                .daily   = daily ? std::optional<billing_api::CentsOrZero>(billing::deposits::getNonNegativeCents(*daily)) : std::nullopt,
                                .weekly  = weekly ? std::optional<billing_api::CentsOrZero>(billing::deposits::getNonNegativeCents(*weekly)) : std::nullopt,
                                .monthly = monthly ? std::optional<billing_api::CentsOrZero>(billing::deposits::getNonNegativeCents(*monthly)) : std::nullopt,
                              }),
                              "GlobalLimitSettings");
}

GlobalLimitUsageData usage(std::int64_t approved, std::int64_t pending)
{
  return billing::expectValid(GlobalLimitUsageDataValidator::create({
                                .approved = billing::deposits::getAnyCents(approved),
                                .pending  = billing::deposits::getAnyCents(pending),
                              }),
                              "GlobalLimitUsageData");
}

boxpp::Uuid uuidOf(const std::string& text)
{
  const std::optional<boxpp::Uuid> made = boxpp::Uuid::create(text).value;
  if (!made)
  {
    boxpp::fatal("a test uuid isn't one");
  }

  return *made;
}

PaymentTransactionData row(std::int64_t id,
                           const std::string& uuid,
                           TransactionType type,
                           billing_api::Currency currency,
                           std::int64_t amount,
                           std::chrono::system_clock::time_point createdAt)
{
  const std::optional<billing_api::PaymentTransactionRowId> rowId = billing_api::PaymentTransactionRowId::create(id).value;
  const std::optional<billing_api::PlayerId> player               = billing_api::PlayerId::create(std::uint64_t{7}).value;
  if (!rowId || !player)
  {
    boxpp::fatal("a test row id isn't one");
  }

  return billing::expectValid(PaymentTransactionDataValidator::create({
                                .id                       = *rowId,
                                .uuid                     = uuidOf(uuid),
                                .player_id                = *player,
                                .type_id                  = type,
                                .money_type_id            = billing_api::MoneyType::RealMoney,
                                .currency_id              = currency,
                                .amount                   = billing::deposits::getAnyCents(amount),
                                .fee                      = billing::deposits::getNonNegativeCents(0),
                                .country_tax              = billing::deposits::getNonNegativeCents(0),
                                .resolution_id            = std::nullopt,
                                .psp_id                   = billing_api::PspId::Payplay,
                                .player_payment_method_id = std::nullopt,
                                .psp_transaction_id       = std::nullopt,
                                .request_to_psp           = std::nullopt,
                                .psp_response             = std::nullopt,
                                .commentary               = std::nullopt,
                                .fiscal_receipt_id        = std::nullopt,
                                .created_at               = createdAt,
                              }),
                              "PaymentTransactionData");
}

const std::string first  = "11111111-1111-4111-8111-111111111111";
const std::string second = "22222222-2222-4222-8222-222222222222";
const std::string third  = "33333333-3333-4333-8333-333333333333";

TEST(DepositLimits, CriticalFailures)
{
  EXPECT_FALSE(isCriticalFailure(LimitCheckResult::Updated));
  EXPECT_FALSE(isCriticalFailure(LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit));
  EXPECT_FALSE(isCriticalFailure(LimitCheckResult::PartiallyUpdatedDueToGlobalDepositLimit));
  EXPECT_FALSE(isCriticalFailure(LimitCheckResult::MandatoryWithdrawalRemainderLimitCrossed));
  EXPECT_TRUE(isCriticalFailure(LimitCheckResult::FailedDueToPaymentProviderLimit));
  EXPECT_TRUE(isCriticalFailure(LimitCheckResult::FailedInternally));
  EXPECT_TRUE(isCriticalFailure(LimitCheckResult::FailedDueToLudomanDatabase));
}

TEST(DepositLimits, PspBounds)
{
  const DepositLimitVerdict pspLimit = getPspLimit(bounds(1000, 5000), 999);
  EXPECT_EQ(pspLimit.result(), LimitCheckResult::FailedDueToPaymentProviderLimit);
  EXPECT_EQ(pspLimit.crossed_limit()->value(), 1000);
  EXPECT_EQ(pspLimit.allowed().value(), 0);
  const DepositLimitVerdict above = getPspLimit(bounds(1000, 5000), 6000);
  EXPECT_EQ(above.result(), LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit);
  EXPECT_EQ(above.allowed().value(), 5000);
  const DepositLimitVerdict inside = getPspLimit(bounds(1000, 5000), 5000);
  EXPECT_EQ(inside.result(), LimitCheckResult::Updated);
  EXPECT_EQ(inside.allowed().value(), 5000);
  const DepositLimitVerdict none = getPspLimit(std::nullopt, 5000);
  EXPECT_EQ(none.result(), LimitCheckResult::FailedInternally);
  EXPECT_FALSE(none.crossed_limit().has_value());
}

TEST(DepositLimits, TrafficMinimumOnlyInTheSameMoneyConfig)
{
  ASSERT_TRUE(getTrafficMinimumLimit(usd(2000), usd(1999)).has_value());
  EXPECT_EQ(getTrafficMinimumLimit(usd(2000), usd(1999))->result(), LimitCheckResult::FailedDueToPaymentProviderLimit);
  EXPECT_FALSE(getTrafficMinimumLimit(usd(2000), usd(2000)).has_value());
  EXPECT_FALSE(getTrafficMinimumLimit(std::nullopt, usd(1)).has_value());
}

TEST(DepositLimits, GlobalWindowExhausted)
{
  const std::optional<DepositLimitVerdict> globalDepositLimit =
    getGlobalDepositLimit(limits(10000, 50000, 100000), usage(6000, 4000), usage(0, 0), usage(0, 0), 100);

  ASSERT_TRUE(globalDepositLimit.has_value());
  EXPECT_EQ(globalDepositLimit->result(), LimitCheckResult::FailedDueToGlobalDepositLimit);
  EXPECT_EQ(globalDepositLimit->crossed_limit()->value(), 10000);
  EXPECT_EQ(globalDepositLimit->allowed().value(), 0);
}

TEST(DepositLimits, GlobalSmallestRemainderDecides)
{
  // daily leaves 9000, weekly 2000, monthly 50000: the weekly limit decides.
  const std::optional<DepositLimitVerdict> globalDepositLimit =
    getGlobalDepositLimit(limits(10000, 20000, 100000), usage(1000, 0), usage(18000, 0), usage(50000, 0), 1500);

  ASSERT_TRUE(globalDepositLimit.has_value());
  EXPECT_EQ(globalDepositLimit->result(), LimitCheckResult::Updated);
  EXPECT_EQ(globalDepositLimit->crossed_limit()->value(), 20000);
  EXPECT_EQ(globalDepositLimit->allowed().value(), 1500);

  const std::optional<DepositLimitVerdict> partial =
    getGlobalDepositLimit(limits(10000, 20000, 100000), usage(1000, 0), usage(18000, 0), usage(50000, 0), 2000);

  ASSERT_TRUE(partial.has_value());
  // Exactly the remainder is not more than it: a partial result allowing the remainder (BC:3304-3312).
  EXPECT_EQ(partial->result(), LimitCheckResult::PartiallyUpdatedDueToGlobalDepositLimit);
  EXPECT_EQ(partial->allowed().value(), 2000);
}

TEST(DepositLimits, GlobalWithoutLimits)
{
  EXPECT_FALSE(getGlobalDepositLimit(limits(std::nullopt, std::nullopt, std::nullopt), usage(0, 0), usage(0, 0), usage(0, 0), 100).has_value());

  const std::optional<DepositLimitVerdict> monthlyOnly =
    getGlobalDepositLimit(limits(std::nullopt, std::nullopt, 500), usage(0, 0), usage(0, 0), usage(400, 50), 100);

  ASSERT_TRUE(monthlyOnly.has_value());
  EXPECT_EQ(monthlyOnly->result(), LimitCheckResult::PartiallyUpdatedDueToGlobalDepositLimit);
  EXPECT_EQ(monthlyOnly->allowed().value(), 50);
}

TEST(DepositLimits, LudomanFirst)
{
  const DepositLimitVerdict decided = decideDepositLimits(1000,
                                                          getAccountLimit(getAccount(LimitCheckResult::FailedDueToLudomanDatabase, 0)),
                                                          getTrafficMinimumLimit(usd(5000), usd(1000)),
                                                          getPspLimit(bounds(2000, 9000), 1000),
                                                          std::nullopt);

  EXPECT_EQ(decided.result(), LimitCheckResult::FailedDueToLudomanDatabase);
}

TEST(DepositLimits, TrafficMinimumBeforePsp)
{
  const DepositLimitVerdict decided = decideDepositLimits(1000,
                                                          getAccountLimit(getAccount(LimitCheckResult::Updated, 1000)),
                                                          getTrafficMinimumLimit(usd(5000), usd(1000)),
                                                          getPspLimit(bounds(2000, 9000), 1000),
                                                          std::nullopt);

  EXPECT_EQ(decided.result(), LimitCheckResult::FailedDueToPaymentProviderLimit);
  EXPECT_EQ(decided.crossed_limit()->value(), 5000);
}

TEST(DepositLimits, PspFailureBeforePlayerLimits)
{
  const DepositLimitVerdict decided = decideDepositLimits(
    1000, getAccountLimit(getAccount(LimitCheckResult::FailedDueToPlayerDepositLimit, 0)), std::nullopt, getPspLimit(bounds(2000, 9000), 1000), std::nullopt);

  EXPECT_EQ(decided.result(), LimitCheckResult::FailedDueToPaymentProviderLimit);
}

TEST(DepositLimits, LeastAllowedWins)
{
  const std::optional<DepositLimitVerdict> global =
    getGlobalDepositLimit(limits(10000, std::nullopt, std::nullopt), usage(7000, 0), usage(0, 0), usage(0, 0), 5000);

  const DepositLimitVerdict decided = decideDepositLimits(5000,
                                                          getAccountLimit(getAccount(LimitCheckResult::PartiallyUpdatedDueToPlayerDepositLimit, 4000)),
                                                          std::nullopt,
                                                          getPspLimit(bounds(100, 4500), 5000),
                                                          global);

  EXPECT_EQ(decided.result(), LimitCheckResult::PartiallyUpdatedDueToGlobalDepositLimit);
  EXPECT_EQ(decided.allowed().value(), 3000);
}

TEST(DepositLimits, EverythingAllows)
{
  const DepositLimitVerdict decided =
    decideDepositLimits(5000, getAccountLimit(getAccount(LimitCheckResult::Updated, 5000)), std::nullopt, getPspLimit(bounds(100, 9000), 5000), std::nullopt);

  EXPECT_EQ(decided.result(), LimitCheckResult::Updated);
  EXPECT_EQ(decided.allowed().value(), 5000);
  const boxpp::ServiceResult<std::optional<std::string>> refusalText = getRefusalText(decided, usd(5000));
  ASSERT_TRUE(refusalText.ok());
  EXPECT_FALSE(refusalText.value->has_value());
}

TEST(DepositLimits, RefusalTextAsToday)
{
  const boxpp::ServiceResult<std::optional<std::string>> refusalText = getRefusalText(getPspLimit(bounds(1000, 5000), 6000), usd(6000));
  ASSERT_TRUE(refusalText.ok());
  ASSERT_TRUE(refusalText.value->has_value());
  EXPECT_EQ(**refusalText.value, "request failed due to deposit limit[PartiallyUpdatedDueToPaymentProviderLimit -> $50.00], requested: 6000, allowed: 5000");
}

TEST(DepositLimits, RefusalWithoutCrossedLimitIsInternal)
{
  const boxpp::ServiceResult<std::optional<std::string>> refusalText = getRefusalText(getPspLimit(std::nullopt, 6000), usd(6000));
  EXPECT_FALSE(refusalText.ok());
}

TEST(GlobalLimitUsage, ApprovedInTheWindowAndPendingForever)
{
  const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
  const std::chrono::system_clock::time_point old = now - std::chrono::hours(24 * 40);

  const MoneyConfig usdConfig = billing::expectValid(MoneyConfigValidator::create({
                                                       .money_type_id = billing_api::MoneyType::RealMoney,
                                                       .currency_id   = billing_api::Currency::USD,
                                                     }),
                                                     "MoneyConfig");

  const std::vector<PaymentTransactionData> rows{
    // Approved yesterday: in the weekly window.
    row(1, first, TransactionType::DepositRequestedByPlayer, billing_api::Currency::USD, 1000, now - std::chrono::hours(25)),
    row(2, first, TransactionType::DepositWebhookApprovedByPaymentProvider, billing_api::Currency::USD, 1000, now - std::chrono::hours(24)),
    // Pending since long ago: counts in every window.
    row(3, second, TransactionType::DepositRequestedByPlayer, billing_api::Currency::USD, 300, old),
    row(4, second, TransactionType::DepositLinkGeneratedByPaymentProvider, billing_api::Currency::USD, 300, old),
    // Declined: nothing.
    row(5, third, TransactionType::DepositRequestedByPlayer, billing_api::Currency::USD, 50, now),
    row(6, third, TransactionType::DepositWebhookDeclinedByPaymentProvider, billing_api::Currency::USD, 50, now),
    // Another currency: nothing.
    row(7, "44444444-4444-4444-8444-444444444444", TransactionType::DepositRequestedByPlayer, billing_api::Currency::EUR, 70, now),
  };

  const GlobalLimitUsageData globalLimitUsage = getGlobalLimitUsage(rows, usdConfig, now - std::chrono::hours(24 * 7));
  EXPECT_EQ(globalLimitUsage.approved().value(), 1000);
  EXPECT_EQ(globalLimitUsage.pending().value(), 300);
  const GlobalLimitUsageData daily = getGlobalLimitUsage(rows, usdConfig, now - std::chrono::hours(23));
  EXPECT_EQ(daily.approved().value(), 0);
  EXPECT_EQ(daily.pending().value(), 300);
}

} // namespace
