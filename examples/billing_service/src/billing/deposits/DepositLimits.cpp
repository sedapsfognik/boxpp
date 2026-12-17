#include "billing/deposits/DepositLimits.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "billing/money/Amounts.hpp"
#include "generated/cpp/enums/LimitCheckResultConversions.hpp"
#include "generated/cpp/models/core/DepositLimitVerdictValidator.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace billing::deposits
{

namespace
{

DepositLimitVerdict verdict(billing_api::LimitCheckResult result, std::optional<std::int64_t> crossed, std::int64_t allowed) noexcept
{
  return expectValid(DepositLimitVerdictValidator::create({
                       .result        = result,
                       .crossed_limit = crossed ? std::optional<billing_api::CentsOrZero>(nonNegativeCents(*crossed)) : std::nullopt,
                       .allowed       = nonNegativeCents(allowed),
                     }),
                     "DepositLimitVerdict");
}

bool isLudomanRefusal(billing_api::LimitCheckResult result) noexcept
{
  return result == billing_api::LimitCheckResult::FailedDueToLudomanDatabase ||
         result == billing_api::LimitCheckResult::FailedDueToLudomanDatabaseCheckFailedDueToInternalError ||
         result == billing_api::LimitCheckResult::FailedDueToLudomanDatabaseCheckFailedDueToExternalError;
}

// Today's CurrencyTools::currencyToSymbol (games/engine/src/engine/money/Currency.cpp:66-76).
std::string currencySymbol(billing_api::Currency currency) noexcept
{
  switch (currency)
  {
    case billing_api::Currency::GBP:
      return "£";
    case billing_api::Currency::EUR:
      return "€";
    case billing_api::Currency::USD:
      return "$";
    case billing_api::Currency::TournamentChip:
      return "TC";
    case billing_api::Currency::PlayMoneyChip:
      return "PMC";
    case billing_api::Currency::UAH:
      return "₴";
    case billing_api::Currency::CastaCoin:
      return "★";
    case billing_api::Currency::KZT:
      return "₸";
    case billing_api::Currency::UZS:
      return "сўм";
    case billing_api::Currency::BRL:
      return "R$";
    case billing_api::Currency::ARS:
      return "ARS";
    case billing_api::Currency::USDT:
      return "₮";
  }

  return "E";
}

// Today's Funds::toString (games/engine/src/engine/money/Funds.cpp:32-68): the symbol, then whole chips for
// TournamentChip, else the amount in major units with two decimals.
std::string fundsText(billing_api::Currency currency, std::int64_t cents) noexcept
{
  return currencySymbol(currency) + (currency == billing_api::Currency::TournamentChip ? std::to_string(cents) : money::decimalText(cents));
}

} // namespace

bool isCriticalFailure(billing_api::LimitCheckResult result) noexcept
{
  switch (result)
  {
    case billing_api::LimitCheckResult::Updated:
    case billing_api::LimitCheckResult::PartiallyUpdatedDueToLowBalance:
    case billing_api::LimitCheckResult::PartiallyUpdatedDueToPlayerDepositLimit:
    case billing_api::LimitCheckResult::PartiallyUpdatedDueToGlobalDepositLimit:
    case billing_api::LimitCheckResult::PartiallyUpdatedDueToGlobalWithdrawalLimit:
    case billing_api::LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit:
    case billing_api::LimitCheckResult::MandatoryWithdrawalRemainderLimitCrossed:
    case billing_api::LimitCheckResult::PartiallyUpdatedDueToBalanceRemainder:
      return false;
    default:
      return true;
  }
}

std::optional<DepositLimitVerdict> trafficMinimumLimit(const std::optional<Funds>& minimum, const Funds& requested) noexcept
{
  if (!minimum || minimum->money_type_id() != requested.money_type_id() || minimum->currency_id() != requested.currency_id() ||
      requested.amount().value() >= minimum->amount().value())
  {
    return std::nullopt;
  }

  return verdict(billing_api::LimitCheckResult::FailedDueToPaymentProviderLimit, minimum->amount().value(), 0);
}

DepositLimitVerdict pspLimit(const std::optional<PspHintsData>& hints, std::int64_t requested) noexcept
{
  if (!hints)
  {
    return verdict(billing_api::LimitCheckResult::FailedInternally, std::nullopt, 0);
  }

  if (requested < hints->min_deposit().value())
  {
    return verdict(billing_api::LimitCheckResult::FailedDueToPaymentProviderLimit, hints->min_deposit().value(), 0);
  }

  if (requested > hints->max_deposit().value())
  {
    return verdict(billing_api::LimitCheckResult::PartiallyUpdatedDueToPaymentProviderLimit, hints->max_deposit().value(), hints->max_deposit().value());
  }

  return verdict(billing_api::LimitCheckResult::Updated, std::nullopt, requested);
}

DepositLimitVerdict accountLimit(const LimitCheckAnswer& answer) noexcept
{
  return verdict(answer.result(), answer.allowed().value(), answer.allowed().value());
}

std::optional<DepositLimitVerdict> globalDepositLimit(const GlobalLimitSettings& limits,
                                                      const GlobalLimitUsageData& daily,
                                                      const GlobalLimitUsageData& weekly,
                                                      const GlobalLimitUsageData& monthly,
                                                      std::int64_t requested) noexcept
{
  // TODO(billing): today all three limits are required settings (SET:355-358); here a window without one is
  // not checked.
  const std::vector<std::pair<std::optional<billing_api::CentsOrZero>, const GlobalLimitUsageData*>> windows{
    {limits.daily(), &daily},
    {limits.weekly(), &weekly},
    {limits.monthly(), &monthly},
  };

  // (the limit, what is left of it) per configured window, in today's order.
  std::vector<std::pair<std::int64_t, std::int64_t>> remainders;
  for (const auto& [limit, usage] : windows)
  {
    if (!limit)
    {
      continue;
    }

    const std::int64_t total     = usage->approved().value() + usage->pending().value();
    const std::int64_t remaining = std::max<std::int64_t>(limit->value() - total, 0);
    if (remaining == 0)
    {
      return verdict(billing_api::LimitCheckResult::FailedDueToGlobalDepositLimit, limit->value(), 0);
    }

    remainders.emplace_back(limit->value(), remaining);
  }

  if (remainders.empty())
  {
    return std::nullopt;
  }

  const auto smallest = std::min_element(remainders.begin(),
                                         remainders.end(),
                                         [](const std::pair<std::int64_t, std::int64_t>& first, const std::pair<std::int64_t, std::int64_t>& second)
                                         {
                                           return first.second < second.second;
                                         });

  if (smallest->second - requested > 0)
  {
    return verdict(billing_api::LimitCheckResult::Updated, smallest->first, requested);
  }

  return verdict(billing_api::LimitCheckResult::PartiallyUpdatedDueToGlobalDepositLimit, smallest->first, smallest->second);
}

DepositLimitVerdict decideDepositLimits(std::int64_t requested,
                                        const DepositLimitVerdict& account,
                                        const std::optional<DepositLimitVerdict>& traffic,
                                        const DepositLimitVerdict& psp,
                                        const std::optional<DepositLimitVerdict>& global) noexcept
{
  // Ludoman is today's first check (BC:2710-2713); the player's own limits come after the provider's bounds
  // (BC:4180-4183).
  if (isLudomanRefusal(account.result()))
  {
    return account;
  }

  if (traffic)
  {
    return *traffic;
  }

  std::vector<DepositLimitVerdict> candidates{verdict(billing_api::LimitCheckResult::Updated, std::nullopt, requested)};
  if (isCriticalFailure(psp.result()))
  {
    return psp;
  }

  candidates.push_back(psp);
  if (isCriticalFailure(account.result()))
  {
    return account;
  }

  candidates.push_back(account);
  if (global)
  {
    if (isCriticalFailure(global->result()))
    {
      return *global;
    }

    candidates.push_back(*global);
  }

  const auto least = std::min_element(candidates.begin(),
                                      candidates.end(),
                                      [](const DepositLimitVerdict& first, const DepositLimitVerdict& second)
                                      {
                                        return first.allowed().value() < second.allowed().value();
                                      });

  return *least;
}

boxpp::ServiceResult<std::optional<std::string>> refusalText(const DepositLimitVerdict& decided, const Funds& requested) noexcept
{
  if (decided.allowed().value() >= requested.amount().value())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::of(std::nullopt);
  }

  if (!decided.crossed_limit())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(internal("Funds::toString -> incorrect funds currency: Invalid"));
  }

  const std::string text = "request failed due to deposit limit[" + billing_api::toStringStd(decided.result()) + " -> " +
                           fundsText(requested.currency_id(), decided.crossed_limit()->value()) +
                           "], requested: " + std::to_string(requested.amount().value()) + ", allowed: " + std::to_string(decided.allowed().value());
  return boxpp::ServiceResult<std::optional<std::string>>::of(std::optional<std::string>(text));
}

} // namespace billing::deposits
