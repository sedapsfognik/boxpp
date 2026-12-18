#include "logic/cashier/CashierHints.hpp"

#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/CashierPspValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/deposits/CentsValues.hpp"

#include <algorithm>

#include <boxpp/CheckedAccess.hpp>

namespace billing::cashier
{

std::int64_t getCashierMinDeposit(std::int64_t rowMinimum, const std::optional<Funds>& trafficMinimum) noexcept
{
  if (!trafficMinimum)
  {
    return rowMinimum;
  }

  return trafficMinimum->amount().value() < rowMinimum ? rowMinimum : trafficMinimum->amount().value();
}

std::vector<billing_api::CentsOrZero>
getAdaptedDepositHints(std::int64_t minDeposit, const std::vector<billing_api::CentsOrZero>& hints, std::uint32_t maxHints) noexcept
{
  const auto first = std::find_if(hints.begin(),
                                  hints.end(),
                                  [minDeposit](const billing_api::CentsOrZero& hint)
                                  {
                                    return hint.value() >= minDeposit;
                                  });

  const auto from           = first == hints.end() ? hints.begin() : first;
  const std::uint64_t left  = static_cast<std::uint64_t>(std::distance(from, hints.end()));
  const std::uint64_t count = std::min<std::uint64_t>(maxHints, left);
  return std::vector<billing_api::CentsOrZero>(from, from + static_cast<std::int64_t>(count));
}

std::int64_t getDefaultDeposit(const std::vector<billing_api::CentsOrZero>& adaptedHints, std::int64_t minDeposit) noexcept
{
  const billing_api::CentsOrZero* const second = boxpp::elementAt(adaptedHints, 1);
  return second ? second->value() : minDeposit;
}

std::int64_t getMinWithdrawal(const std::vector<billing_api::CentsOrZero>& steps, std::uint64_t finishedWithdrawals) noexcept
{
  if (steps.empty())
  {
    return 0;
  }

  const std::uint64_t last                   = static_cast<std::uint64_t>(steps.size()) - 1;
  const billing_api::CentsOrZero* const step = boxpp::elementAt(steps, std::min(finishedWithdrawals, last));
  return step ? step->value() : 0;
}

CashierPsp getCashierPsp(const PspData& psp,
                         const PspHintsData& hints,
                         const std::optional<Funds>& trafficMinimum,
                         std::int64_t depositLimitRemaining,
                         std::uint64_t finishedWithdrawals,
                         const FundsOrZero& depositFee,
                         std::uint32_t maxHints) noexcept
{
  const std::int64_t cashierMinDeposit                            = getCashierMinDeposit(hints.minDeposit().value(), trafficMinimum);
  const std::vector<billing_api::CentsOrZero> adaptedDepositHints = getAdaptedDepositHints(cashierMinDeposit, hints.depositHints(), maxHints);
  const std::int64_t maxDeposit                                   = std::min(depositLimitRemaining, hints.maxDeposit().value());
  const bool depositClosed                                        = maxDeposit < cashierMinDeposit;
  const std::int64_t minWithdrawal                                = getMinWithdrawal(hints.withdrawalSteps(), finishedWithdrawals);
  const std::int64_t maxWithdrawal                                = hints.maxWithdrawal().value();
  const bool withdrawalClosed                                     = maxWithdrawal < minWithdrawal;
  return expectValid(CashierPspValidator::create({
                       .pspId              = hints.pspId(),
                       .psp                = billing_api::toStringStd(hints.pspId()),
                       .currencyId         = hints.currencyId(),
                       .minDeposit         = deposits::getNonNegativeCents(depositClosed ? 0 : cashierMinDeposit),
                       .maxDeposit         = deposits::getNonNegativeCents(depositClosed ? 0 : maxDeposit),
                       .depositFeeRatio    = psp.depositFeeRatio() ? psp.depositFeeRatio()->value() : 0.0,
                       .depositFeeFunds    = depositFee,
                       .withdrawalFeeRatio = psp.withdrawalFeeRatio() ? psp.withdrawalFeeRatio()->value() : 0.0,
                       .withdrawalFeeCents = psp.withdrawalFeeCents(),
                       .defaultDeposit     = deposits::getNonNegativeCents(depositClosed ? 0 : getDefaultDeposit(adaptedDepositHints, cashierMinDeposit)),
                       .depositHints       = adaptedDepositHints,
                       .minWithdrawal      = deposits::getNonNegativeCents(withdrawalClosed ? 0 : minWithdrawal),
                       .maxWithdrawal      = deposits::getNonNegativeCents(withdrawalClosed ? 0 : maxWithdrawal),
                       .defaultWithdrawal  = deposits::getNonNegativeCents(withdrawalClosed ? 0 : hints.defaultWithdrawal().value()),
                       .withdrawalHints    = hints.withdrawalHints(),
                       .logoUrl            = psp.logoUrl(),
                       .depositPromo       = std::nullopt,
                     }),
                     "CashierPsp");
}

} // namespace billing::cashier
