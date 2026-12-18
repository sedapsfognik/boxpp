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
                         const FundsOrZero& getDepositFee,
                         std::uint32_t maxHints) noexcept
{
  const std::int64_t cashierMinDeposit                            = getCashierMinDeposit(hints.min_deposit().value(), trafficMinimum);
  const std::vector<billing_api::CentsOrZero> adaptedDepositHints = getAdaptedDepositHints(cashierMinDeposit, hints.deposit_hints(), maxHints);
  const std::int64_t maxDeposit                                   = std::min(depositLimitRemaining, hints.max_deposit().value());
  const bool depositClosed                                        = maxDeposit < cashierMinDeposit;
  const std::int64_t minWithdrawal                                = getMinWithdrawal(hints.withdrawal_steps(), finishedWithdrawals);
  const std::int64_t maxWithdrawal                                = hints.max_withdrawal().value();
  const bool withdrawalClosed                                     = maxWithdrawal < minWithdrawal;
  return expectValid(CashierPspValidator::create({
                       .psp_id               = hints.psp_id(),
                       .psp                  = billing_api::toStringStd(hints.psp_id()),
                       .currency_id          = hints.currency_id(),
                       .min_deposit          = deposits::getNonNegativeCents(depositClosed ? 0 : cashierMinDeposit),
                       .max_deposit          = deposits::getNonNegativeCents(depositClosed ? 0 : maxDeposit),
                       .deposit_fee_ratio    = psp.deposit_fee_ratio() ? psp.deposit_fee_ratio()->value() : 0.0,
                       .deposit_fee_funds    = depositFee,
                       .withdrawal_fee_ratio = psp.withdrawal_fee_ratio() ? psp.withdrawal_fee_ratio()->value() : 0.0,
                       .withdrawal_fee_cents = psp.withdrawal_fee_cents(),
                       .default_deposit      = deposits::getNonNegativeCents(depositClosed ? 0 : getDefaultDeposit(adaptedDepositHints, cashierMinDeposit)),
                       .deposit_hints        = adaptedDepositHints,
                       .min_withdrawal       = deposits::getNonNegativeCents(withdrawalClosed ? 0 : minWithdrawal),
                       .max_withdrawal       = deposits::getNonNegativeCents(withdrawalClosed ? 0 : maxWithdrawal),
                       .default_withdrawal   = deposits::getNonNegativeCents(withdrawalClosed ? 0 : hints.default_withdrawal().value()),
                       .withdrawal_hints     = hints.withdrawal_hints(),
                       .logo_url             = psp.logo_url(),
                       .deposit_promo        = std::nullopt,
                     }),
                     "CashierPsp");
}

} // namespace billing::cashier
