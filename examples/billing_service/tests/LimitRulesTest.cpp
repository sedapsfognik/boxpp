// The arithmetic of today's withdrawal limits (BalanceController.cpp:2782-2866, 3211-3440;
// PlayerData.cpp:1175-1195; WithdrawalAPI.cpp:2567-2599).

#include "logic/withdrawals/LimitRules.hpp"

#include "generated/cpp/models/withdrawals/GlobalWindowUsageValidator.hpp"
#include "logic/core/ExpectValid.hpp"

#include <limits>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

using billing_api::LimitCheckResult;
using billing_api::WithdrawalErrorCode;

billing_api::CentsOrZero getCentsOrZero(std::int64_t value)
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

  return billing::expectValid(GlobalWindowUsageValidator::create({
                                .window = window,
                                .limit  = getCentsOrZero(limit),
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
  const std::vector<billing_api::CentsOrZero> steps{getCentsOrZero(500), getCentsOrZero(1000), getCentsOrZero(2000)};
  EXPECT_EQ(billing::withdrawals::getMinimumWithdrawal(steps, 0), std::optional<std::int64_t>(500));
  EXPECT_EQ(billing::withdrawals::getMinimumWithdrawal(steps, 1), std::optional<std::int64_t>(1000));
  EXPECT_EQ(billing::withdrawals::getMinimumWithdrawal(steps, 2), std::optional<std::int64_t>(2000));
  EXPECT_EQ(billing::withdrawals::getMinimumWithdrawal(steps, 9), std::optional<std::int64_t>(2000));
  EXPECT_EQ(billing::withdrawals::getMinimumWithdrawal({}, 0), std::nullopt);
}

TEST(LimitRulesTest, PspBounds)
{
  const WithdrawalErrorCode code = WithdrawalErrorCode::WithdrawalPaymentProviderLimitError;
  expectVerdict(billing::withdrawals::getPspLimitVerdict(400, 500, 50000), LimitCheckResult::FailedDueToPaymentProviderLimit, 500, 0, code);
  expectVerdict(billing::withdrawals::getPspLimitVerdict(60000, 500, 50000), LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit, 50000, 50000, code);
  expectVerdict(billing::withdrawals::getPspLimitVerdict(500, 500, 50000), LimitCheckResult::Updated, 0, 500, code);
  expectVerdict(billing::withdrawals::getPspLimitVerdict(500, std::nullopt, 50000), LimitCheckResult::FailedInternally, 0, 0, code);
  EXPECT_TRUE(billing::withdrawals::isCriticalFail(LimitCheckResult::FailedDueToPaymentProviderLimit));
  EXPECT_FALSE(billing::withdrawals::isCriticalFail(LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit));
}

TEST(LimitRulesTest, MandatoryRemainderOfBonusPlayers)
{
  const WithdrawalErrorCode code = WithdrawalErrorCode::WithdrawalMandatoryRemainderLimitError;
  // Not a bonus player, or a balance that doesn't cover the delta: no rule.
  EXPECT_FALSE(billing::withdrawals::getRemainderVerdict(false, 10000, 5000, true, 500, 1000, 200).has_value());
  EXPECT_FALSE(billing::withdrawals::getRemainderVerdict(true, 4000, 5000, true, 500, 1000, 200).has_value());
  // Deposited: the provider's minimum; else the bonus minimum.
  expectVerdict(*billing::withdrawals::getRemainderVerdict(true, 600, 600, true, 500, 1000, 200),
                LimitCheckResult::FailedDueToMandatoryWithdrawalRemainderLimit,
                700,
                0,
                code);
  expectVerdict(*billing::withdrawals::getRemainderVerdict(true, 1100, 900, false, 500, 1000, 200),
                LimitCheckResult::FailedDueToMandatoryWithdrawalRemainderLimit,
                1200,
                0,
                code);
  expectVerdict(*billing::withdrawals::getRemainderVerdict(true, 10000, 9900, true, 500, 1000, 200),
                LimitCheckResult::MandatoryWithdrawalRemainderLimitCrossed,
                200,
                9800,
                code);
  EXPECT_FALSE(billing::withdrawals::getRemainderVerdict(true, 10000, 9800, true, 500, 1000, 200).has_value());
  expectVerdict(*billing::withdrawals::getRemainderVerdict(true, 10000, 9800, true, std::nullopt, 1000, 200), LimitCheckResult::FailedInternally, 0, 0, code);
}

TEST(LimitRulesTest, LowBalance)
{
  EXPECT_FALSE(billing::withdrawals::getLowBalanceVerdict(1000, 1000).has_value());
  expectVerdict(*billing::withdrawals::getLowBalanceVerdict(700, 1000),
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

  expectVerdict(*billing::withdrawals::getGlobalLimitVerdict(usages, 1000), LimitCheckResult::Updated, 50000, 1000, code);
  expectVerdict(*billing::withdrawals::getGlobalLimitVerdict(usages, 4000), LimitCheckResult::PartiallyUpdatedDueToGlobalWithdrawalLimit, 50000, 4000, code);
  expectVerdict(*billing::withdrawals::getGlobalLimitVerdict(usages, 5000), LimitCheckResult::PartiallyUpdatedDueToGlobalWithdrawalLimit, 50000, 4000, code);
  const std::vector<GlobalWindowUsage> exhausted{usage(billing_api::GlobalLimitWindow::Daily, 10000, 12000)};
  expectVerdict(*billing::withdrawals::getGlobalLimitVerdict(exhausted, 1), LimitCheckResult::FailedDueToGlobalWithdrawalLimit, 10000, 0, code);
  EXPECT_FALSE(billing::withdrawals::getGlobalLimitVerdict({}, 1000).has_value());
}

TEST(LimitRulesTest, AllowedByGlobalLimits)
{
  const GlobalAllowance none = billing::withdrawals::getAllowedByGlobalLimits({});
  EXPECT_EQ(none.window(), billing_api::GlobalLimitWindow::Invalid);
  EXPECT_EQ(none.allowed().value(), std::numeric_limits<std::int64_t>::max());

  const GlobalAllowance weekly = billing::withdrawals::getAllowedByGlobalLimits({
    usage(billing_api::GlobalLimitWindow::Daily, 10000, 3000),
    usage(billing_api::GlobalLimitWindow::Weekly, 50000, 46000),
    usage(billing_api::GlobalLimitWindow::Monthly, 54000, 50000),
  });

  EXPECT_EQ(weekly.window(), billing_api::GlobalLimitWindow::Weekly);
  EXPECT_EQ(weekly.allowed().value(), 4000);
  const GlobalAllowance over = billing::withdrawals::getAllowedByGlobalLimits({usage(billing_api::GlobalLimitWindow::Monthly, 1000, 1500)});
  EXPECT_EQ(over.allowed().value(), -500);
}

TEST(LimitRulesTest, TheSmallestVerdictFirstOfEquals)
{
  const WithdrawalLimitVerdict whole = billing::withdrawals::getLimitVerdict(LimitCheckResult::Updated, 0, 5000, std::nullopt);

  const WithdrawalLimitVerdict low =
    billing::withdrawals::getLimitVerdict(LimitCheckResult::PartiallyUpdatedDueToLowBalance, 3000, 3000, WithdrawalErrorCode::WithdrawalLowBalanceLimitError);

  const WithdrawalLimitVerdict global = billing::withdrawals::getLimitVerdict(
    LimitCheckResult::PartiallyUpdatedDueToGlobalWithdrawalLimit, 9000, 3000, WithdrawalErrorCode::GlobalWithdrawalLimitError);

  EXPECT_EQ(billing::withdrawals::getSmallestVerdict({whole, low, global}), low);
  EXPECT_EQ(billing::withdrawals::getSmallestVerdict({whole}), whole);
}
