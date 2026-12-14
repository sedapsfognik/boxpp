// The arithmetic of today's withdrawal limits (BalanceController.cpp:2782-2866, 3211-3440;
// PlayerData.cpp:1175-1195; WithdrawalAPI.cpp:2567-2599).

#include "billing/withdrawals/LimitRules.hpp"

#include "billing/core/ExpectValid.hpp"
#include "generated/cpp/models/withdrawals/GlobalWindowUsageValidator.hpp"

#include <limits>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

using billing_api::LimitCheckResult;
using billing_api::WithdrawalErrorCode;

billing_api::CentsOrZero centsOrZero(std::int64_t value)
{
  const std::optional<billing_api::CentsOrZero> made = billing_api::CentsOrZero::create(value).value;
  if (!made)
  {
    boxpp::fatal("test value refused");
  }
  return *made;
}

GlobalWindowUsage usage(billing_api::GlobalLimitWindow window, std::int64_t limit, std::int64_t total)
{
  const std::optional<billing_api::Cents> cents = billing_api::Cents::create(total).value;
  if (!cents)
  {
    boxpp::fatal("test value refused");
  }
  return billing::expectValid(GlobalWindowUsageValidator::create(GlobalWindowUsage::Fields{
                                .window = window,
                                .limit  = centsOrZero(limit),
                                .total  = *cents,
                              }),
                              "GlobalWindowUsage");
}

void expectVerdict(const WithdrawalLimitVerdict& verdict, LimitCheckResult result, std::int64_t crossed, std::int64_t corrected, WithdrawalErrorCode code)
{
  EXPECT_EQ(verdict.result(), result);
  EXPECT_EQ(verdict.crossed_limit().value(), crossed);
  EXPECT_EQ(verdict.corrected().value(), corrected);
  EXPECT_EQ(verdict.error_code(), code);
}

} // namespace

TEST(LimitRulesTest, MinimumEscalatesWithPayouts)
{
  const std::vector<billing_api::CentsOrZero> steps{centsOrZero(500), centsOrZero(1000), centsOrZero(2000)};
  EXPECT_EQ(billing::withdrawals::minimumWithdrawal(steps, 0), std::optional<std::int64_t>(500));
  EXPECT_EQ(billing::withdrawals::minimumWithdrawal(steps, 1), std::optional<std::int64_t>(1000));
  EXPECT_EQ(billing::withdrawals::minimumWithdrawal(steps, 2), std::optional<std::int64_t>(2000));
  EXPECT_EQ(billing::withdrawals::minimumWithdrawal(steps, 9), std::optional<std::int64_t>(2000));
  EXPECT_EQ(billing::withdrawals::minimumWithdrawal({}, 0), std::nullopt);
}

TEST(LimitRulesTest, ProviderBounds)
{
  const WithdrawalErrorCode code = WithdrawalErrorCode::WithdrawalPaymentProviderLimitError;
  expectVerdict(billing::withdrawals::providerLimitVerdict(400, 500, 50000), LimitCheckResult::FailedDueToPaymentProviderLimit, 500, 0, code);
  expectVerdict(billing::withdrawals::providerLimitVerdict(60000, 500, 50000), LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit, 50000, 50000, code);
  expectVerdict(billing::withdrawals::providerLimitVerdict(500, 500, 50000), LimitCheckResult::Updated, 0, 500, code);
  expectVerdict(billing::withdrawals::providerLimitVerdict(500, std::nullopt, 50000), LimitCheckResult::FailedInternally, 0, 0, code);
  EXPECT_TRUE(billing::withdrawals::isCriticalFail(LimitCheckResult::FailedDueToPaymentProviderLimit));
  EXPECT_FALSE(billing::withdrawals::isCriticalFail(LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit));
}

TEST(LimitRulesTest, MandatoryRemainderOfBonusPlayers)
{
  const WithdrawalErrorCode code = WithdrawalErrorCode::WithdrawalMandatoryRemainderLimitError;
  // Not a bonus player, or a balance that doesn't cover the delta: no rule.
  EXPECT_FALSE(billing::withdrawals::remainderVerdict(false, 10000, 5000, true, 500, 1000, 200).has_value());
  EXPECT_FALSE(billing::withdrawals::remainderVerdict(true, 4000, 5000, true, 500, 1000, 200).has_value());
  // Deposited: the provider's minimum; else the bonus minimum.
  expectVerdict(*billing::withdrawals::remainderVerdict(true, 600, 600, true, 500, 1000, 200),
                LimitCheckResult::FailedDueToMandatoryWithdrawalRemainderLimit,
                700,
                0,
                code);
  expectVerdict(*billing::withdrawals::remainderVerdict(true, 1100, 900, false, 500, 1000, 200),
                LimitCheckResult::FailedDueToMandatoryWithdrawalRemainderLimit,
                1200,
                0,
                code);
  expectVerdict(*billing::withdrawals::remainderVerdict(true, 10000, 9900, true, 500, 1000, 200),
                LimitCheckResult::MandatoryWithdrawalRemainderLimitCrossed,
                200,
                9800,
                code);
  EXPECT_FALSE(billing::withdrawals::remainderVerdict(true, 10000, 9800, true, 500, 1000, 200).has_value());
  expectVerdict(*billing::withdrawals::remainderVerdict(true, 10000, 9800, true, std::nullopt, 1000, 200), LimitCheckResult::FailedInternally, 0, 0, code);
}

TEST(LimitRulesTest, LowBalance)
{
  EXPECT_FALSE(billing::withdrawals::lowBalanceVerdict(1000, 1000).has_value());
  expectVerdict(*billing::withdrawals::lowBalanceVerdict(700, 1000),
                LimitCheckResult::PartiallyUpdatedDueToLowBalance,
                700,
                700,
                WithdrawalErrorCode::WithdrawalLowBalanceLimitError);
}

TEST(LimitRulesTest, GlobalLimits)
{
  const WithdrawalErrorCode code = WithdrawalErrorCode::GlobalWithdrawalLimitError;
  const std::vector<GlobalWindowUsage> usages{
    usage(billing_api::GlobalLimitWindow::Daily, 10000, 3000),
    usage(billing_api::GlobalLimitWindow::Weekly, 50000, 46000),
    usage(billing_api::GlobalLimitWindow::Monthly, 100000, 0),
  };
  expectVerdict(*billing::withdrawals::globalLimitVerdict(usages, 1000), LimitCheckResult::Updated, 50000, 1000, code);
  expectVerdict(*billing::withdrawals::globalLimitVerdict(usages, 4000), LimitCheckResult::PartiallyUpdatedDueToGlobalWithdrawalLimit, 50000, 4000, code);
  expectVerdict(*billing::withdrawals::globalLimitVerdict(usages, 5000), LimitCheckResult::PartiallyUpdatedDueToGlobalWithdrawalLimit, 50000, 4000, code);
  const std::vector<GlobalWindowUsage> exhausted{usage(billing_api::GlobalLimitWindow::Daily, 10000, 12000)};
  expectVerdict(*billing::withdrawals::globalLimitVerdict(exhausted, 1), LimitCheckResult::FailedDueToGlobalWithdrawalLimit, 10000, 0, code);
  EXPECT_FALSE(billing::withdrawals::globalLimitVerdict({}, 1000).has_value());
}

TEST(LimitRulesTest, AllowedByGlobalLimits)
{
  const GlobalAllowance none = billing::withdrawals::allowedByGlobalLimits({});
  EXPECT_EQ(none.window(), billing_api::GlobalLimitWindow::Invalid);
  EXPECT_EQ(none.allowed().value(), std::numeric_limits<std::int64_t>::max());
  const GlobalAllowance weekly = billing::withdrawals::allowedByGlobalLimits({
    usage(billing_api::GlobalLimitWindow::Daily, 10000, 3000),
    usage(billing_api::GlobalLimitWindow::Weekly, 50000, 46000),
    usage(billing_api::GlobalLimitWindow::Monthly, 54000, 50000),
  });
  EXPECT_EQ(weekly.window(), billing_api::GlobalLimitWindow::Weekly);
  EXPECT_EQ(weekly.allowed().value(), 4000);
  const GlobalAllowance over = billing::withdrawals::allowedByGlobalLimits({usage(billing_api::GlobalLimitWindow::Monthly, 1000, 1500)});
  EXPECT_EQ(over.allowed().value(), -500);
}

TEST(LimitRulesTest, TheSmallestVerdictFirstOfEquals)
{
  const WithdrawalLimitVerdict whole = billing::withdrawals::limitVerdict(LimitCheckResult::Updated, 0, 5000, WithdrawalErrorCode::InvalidWithdrawalErrorCode);
  const WithdrawalLimitVerdict low =
    billing::withdrawals::limitVerdict(LimitCheckResult::PartiallyUpdatedDueToLowBalance, 3000, 3000, WithdrawalErrorCode::WithdrawalLowBalanceLimitError);
  const WithdrawalLimitVerdict global = billing::withdrawals::limitVerdict(
    LimitCheckResult::PartiallyUpdatedDueToGlobalWithdrawalLimit, 9000, 3000, WithdrawalErrorCode::GlobalWithdrawalLimitError);
  EXPECT_EQ(billing::withdrawals::smallestVerdict({whole, low, global}), low);
  EXPECT_EQ(billing::withdrawals::smallestVerdict({whole}), whole);
}
