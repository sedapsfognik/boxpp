#include "logic/withdrawals/LimitRules.hpp"

#include "generated/cpp/models/withdrawals/GlobalAllowanceValidator.hpp"
#include "generated/cpp/models/withdrawals/WithdrawalLimitVerdictValidator.hpp"
#include "logic/core/ExpectValid.hpp"

#include <algorithm>
#include <limits>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/Fatal.hpp>

namespace billing::withdrawals
{

namespace
{

billing_api::Cents getCentsOf(std::int64_t value) noexcept
{
  const std::optional<billing_api::Cents> cents = billing_api::Cents::create(value).value;
  if (!cents)
  {
    boxpp::fatal("Cents refused an i64");
  }

  return *cents;
}

} // namespace

WithdrawalLimitVerdict getLimitVerdict(billing_api::LimitCheckResult result,
                                       std::int64_t crossedLimit,
                                       std::int64_t corrected,
                                       const std::optional<billing_api::WithdrawalErrorCode>& code) noexcept
{
  return expectValid(WithdrawalLimitVerdictValidator::create({
                       .result        = result,
                       .crossed_limit = getCentsOf(crossedLimit),
                       .corrected     = getCentsOf(corrected),
                       .error_code    = code,
                     }),
                     "WithdrawalLimitVerdict");
}

bool isCriticalFail(billing_api::LimitCheckResult result) noexcept
{
  return result != billing_api::LimitCheckResult::Updated && result != billing_api::LimitCheckResult::PartiallyUpdatedDueToLowBalance &&
         result != billing_api::LimitCheckResult::PartiallyUpdatedDueToPlayerDepositLimit &&
         result != billing_api::LimitCheckResult::PartiallyUpdatedDueToGlobalDepositLimit &&
         result != billing_api::LimitCheckResult::PartiallyUpdatedDueToGlobalWithdrawalLimit &&
         result != billing_api::LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit &&
         result != billing_api::LimitCheckResult::MandatoryWithdrawalRemainderLimitCrossed &&
         result != billing_api::LimitCheckResult::PartiallyUpdatedDueToBalanceRemainder;
}

std::optional<std::int64_t> getMinimumWithdrawal(const std::vector<billing_api::CentsOrZero>& steps, std::uint64_t completedPayouts) noexcept
{
  const std::uint64_t count = steps.size();
  if (count == 0)
  {
    return std::nullopt;
  }

  const billing_api::CentsOrZero* step = boxpp::elementAt(steps, std::min(completedPayouts, count - 1));
  if (!step)
  {
    return std::nullopt;
  }

  return step->value();
}

WithdrawalLimitVerdict getPspLimitVerdict(std::int64_t delta, const std::optional<std::int64_t>& minimum, std::int64_t maximum) noexcept
{
  const billing_api::WithdrawalErrorCode code = billing_api::WithdrawalErrorCode::WithdrawalPaymentProviderLimitError;
  if (!minimum)
  {
    return getLimitVerdict(billing_api::LimitCheckResult::FailedInternally, 0, 0, code);
  }

  if (delta < *minimum)
  {
    return getLimitVerdict(billing_api::LimitCheckResult::FailedDueToPaymentProviderLimit, *minimum, 0, code);
  }

  if (delta > maximum)
  {
    return getLimitVerdict(billing_api::LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit, maximum, maximum, code);
  }

  return getLimitVerdict(billing_api::LimitCheckResult::Updated, 0, delta, code);
}

std::optional<WithdrawalLimitVerdict> getRemainderVerdict(bool isBonusPlayer,
                                                          std::int64_t available,
                                                          std::int64_t delta,
                                                          bool hasDeposited,
                                                          const std::optional<std::int64_t>& getPspMinimum,
                                                          std::int64_t minimumWithBonus,
                                                          std::int64_t remainder) noexcept
{
  const billing_api::WithdrawalErrorCode code = billing_api::WithdrawalErrorCode::WithdrawalMandatoryRemainderLimitError;
  if (!isBonusPlayer || available < delta)
  {
    return std::nullopt;
  }

  if (!pspMinimum)
  {
    return getLimitVerdict(billing_api::LimitCheckResult::FailedInternally, 0, 0, code);
  }

  const std::int64_t minimum        = hasDeposited ? *pspMinimum : minimumWithBonus;
  const std::int64_t minimumBalance = minimum + remainder;
  if (available < minimumBalance)
  {
    return getLimitVerdict(billing_api::LimitCheckResult::FailedDueToMandatoryWithdrawalRemainderLimit, minimumBalance, 0, code);
  }

  const std::int64_t maximumWithdrawal = available - remainder;
  if (delta > maximumWithdrawal)
  {
    return getLimitVerdict(billing_api::LimitCheckResult::MandatoryWithdrawalRemainderLimitCrossed, remainder, maximumWithdrawal, code);
  }

  return std::nullopt;
}

std::optional<WithdrawalLimitVerdict> getLowBalanceVerdict(std::int64_t available, std::int64_t delta) noexcept
{
  if (available >= delta)
  {
    return std::nullopt;
  }

  return getLimitVerdict(
    billing_api::LimitCheckResult::PartiallyUpdatedDueToLowBalance, available, available, billing_api::WithdrawalErrorCode::WithdrawalLowBalanceLimitError);
}

std::optional<WithdrawalLimitVerdict> getGlobalLimitVerdict(const std::vector<GlobalWindowUsage>& usages, std::int64_t delta) noexcept
{
  const billing_api::WithdrawalErrorCode code = billing_api::WithdrawalErrorCode::GlobalWithdrawalLimitError;
  std::optional<std::int64_t> tightestLimit;
  std::int64_t tightestLeft = 0;
  for (const GlobalWindowUsage& usage : usages)
  {
    const std::int64_t limit = usage.limit().value();
    const std::int64_t left  = std::max(limit - usage.total().value(), std::int64_t{0});
    if (left == 0)
    {
      return getLimitVerdict(billing_api::LimitCheckResult::FailedDueToGlobalWithdrawalLimit, limit, 0, code);
    }

    if (!tightestLimit || left < tightestLeft)
    {
      tightestLimit = limit;
      tightestLeft  = left;
    }
  }

  if (!tightestLimit)
  {
    // TODO(billing): review — changed from today: with no window configured today's code dereferences
    // the end of an empty list (undefined behaviour; today all three are always configured); here no
    // global limit applies. Today: BalanceController.cpp:3345-3352.
    return std::nullopt;
  }

  if (tightestLeft - delta > 0)
  {
    return getLimitVerdict(billing_api::LimitCheckResult::Updated, *tightestLimit, delta, code);
  }

  return getLimitVerdict(billing_api::LimitCheckResult::PartiallyUpdatedDueToGlobalWithdrawalLimit, *tightestLimit, tightestLeft, code);
}

GlobalAllowance getAllowedByGlobalLimits(const std::vector<GlobalWindowUsage>& usages) noexcept
{
  billing_api::GlobalLimitWindow window = billing_api::GlobalLimitWindow::Invalid;
  std::int64_t allowed                  = std::numeric_limits<std::int64_t>::max();
  for (const GlobalWindowUsage& usage : usages)
  {
    const std::int64_t left = usage.limit().value() - usage.total().value();
    if (left < allowed)
    {
      window  = usage.window();
      allowed = left;
    }
  }

  return expectValid(GlobalAllowanceValidator::create({
                       .window  = window,
                       .allowed = getCentsOf(allowed),
                     }),
                     "GlobalAllowance");
}

WithdrawalLimitVerdict getSmallestVerdict(const std::vector<WithdrawalLimitVerdict>& verdicts) noexcept
{
  const WithdrawalLimitVerdict* smallest = boxpp::firstOf(verdicts);
  if (!smallest)
  {
    boxpp::fatal("smallestVerdict of no verdicts");
  }

  for (const WithdrawalLimitVerdict& verdict : verdicts)
  {
    if (verdict.corrected().value() < smallest->corrected().value())
    {
      smallest = &verdict;
    }
  }

  return *smallest;
}

} // namespace billing::withdrawals
