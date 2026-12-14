#include "billing/cashier/CashierHints.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/CashierProviderValidator.hpp"

#include <algorithm>

#include <boxpp/CheckedAccess.hpp>

namespace billing::cashier
{

std::int64_t cashierMinDeposit(std::int64_t rowMinimum, const std::optional<Funds>& trafficMinimum) noexcept
{
  if (!trafficMinimum)
  {
    return rowMinimum;
  }
  return trafficMinimum->amount().value() < rowMinimum ? rowMinimum : trafficMinimum->amount().value();
}

std::vector<billing_api::CentsOrZero>
adaptedDepositHints(std::int64_t minDeposit, const std::vector<billing_api::CentsOrZero>& hints, std::uint32_t maxHints) noexcept
{
  const auto first          = std::find_if(hints.begin(),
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

std::int64_t defaultDepositOf(const std::vector<billing_api::CentsOrZero>& adaptedHints, std::int64_t minDeposit) noexcept
{
  const billing_api::CentsOrZero* const second = boxpp::elementAt(adaptedHints, 1);
  return second ? second->value() : minDeposit;
}

std::int64_t minWithdrawalOf(const std::vector<billing_api::CentsOrZero>& steps, std::uint64_t finishedWithdrawals) noexcept
{
  if (steps.empty())
  {
    return 0;
  }
  const std::uint64_t last                   = static_cast<std::uint64_t>(steps.size()) - 1;
  const billing_api::CentsOrZero* const step = boxpp::elementAt(steps, std::min(finishedWithdrawals, last));
  return step ? step->value() : 0;
}

CashierProvider cashierProvider(const PaymentProviderData& provider,
                                const ProviderHintsData& hints,
                                const std::optional<Funds>& trafficMinimum,
                                std::int64_t depositLimitRemaining,
                                std::uint64_t finishedWithdrawals,
                                const FundsOrZero& depositFee,
                                std::uint32_t maxHints) noexcept
{
  const std::int64_t minDeposit                            = cashierMinDeposit(hints.min_deposit().value(), trafficMinimum);
  const std::vector<billing_api::CentsOrZero> depositHints = adaptedDepositHints(minDeposit, hints.deposit_hints(), maxHints);
  const std::int64_t maxDeposit                            = std::min(depositLimitRemaining, hints.max_deposit().value());
  const bool depositClosed                                 = maxDeposit < minDeposit;
  const std::int64_t minWithdrawal                         = minWithdrawalOf(hints.withdrawal_steps(), finishedWithdrawals);
  const std::int64_t maxWithdrawal                         = hints.max_withdrawal().value();
  const bool withdrawalClosed                              = maxWithdrawal < minWithdrawal;
  return expectValid(CashierProviderValidator::create(CashierProvider::Fields{
                       .psp_id               = hints.psp_id(),
                       .payment_provider     = billing_api::toStringStd(hints.psp_id()),
                       .currency_id          = hints.currency_id(),
                       .min_deposit          = deposits::nonNegativeCents(depositClosed ? 0 : minDeposit),
                       .max_deposit          = deposits::nonNegativeCents(depositClosed ? 0 : maxDeposit),
                       .deposit_fee_ratio    = provider.deposit_fee_ratio() ? provider.deposit_fee_ratio()->value() : 0.0,
                       .deposit_fee_funds    = depositFee,
                       .withdrawal_fee_ratio = provider.withdrawal_fee_ratio() ? provider.withdrawal_fee_ratio()->value() : 0.0,
                       .withdrawal_fee_cents = provider.withdrawal_fee_cents(),
                       .default_deposit      = deposits::nonNegativeCents(depositClosed ? 0 : defaultDepositOf(depositHints, minDeposit)),
                       .deposit_hints        = depositHints,
                       .min_withdrawal       = deposits::nonNegativeCents(withdrawalClosed ? 0 : minWithdrawal),
                       .max_withdrawal       = deposits::nonNegativeCents(withdrawalClosed ? 0 : maxWithdrawal),
                       .default_withdrawal   = deposits::nonNegativeCents(withdrawalClosed ? 0 : hints.default_withdrawal().value()),
                       .withdrawal_hints     = hints.withdrawal_hints(),
                       .logo_url             = provider.logo_url(),
                       .deposit_promo        = std::nullopt,
                     }),
                     "CashierProvider");
}

} // namespace billing::cashier
