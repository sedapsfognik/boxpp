#pragma once

#include "generated/cpp/models/CashierProvider.hpp"
#include "generated/cpp/models/Funds.hpp"
#include "generated/cpp/models/FundsOrZero.hpp"
#include "generated/cpp/models/storage/PaymentProviderData.hpp"
#include "generated/cpp/models/storage/ProviderHintsData.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace billing::cashier
{

// The cashier's numbers for one provider in one currency (today's getHintsData, PPM:92-144, and
// requestPaymentProvidersInfo, GE:200-262; docs/source-notes/00-core-deposit-flow.md §1.5, §5.3).

/// The minimum deposit: the hints row's, raised to the traffic strategy's minimum when the player has one.
/// TODO(billing): the strategy's minimum is in the base currency and compared raw with any currency's (bug B19);
/// kept.
std::int64_t cashierMinDeposit(std::int64_t rowMinimum, const std::optional<Funds>& trafficMinimum) noexcept;

/// The quick picks from the first hint at or above the minimum, at most `maxHints` of them; when none reaches the
/// minimum, the first `maxHints` (all below it: bug B20, kept).
std::vector<billing_api::CentsOrZero>
adaptedDepositHints(std::int64_t minDeposit, const std::vector<billing_api::CentsOrZero>& hints, std::uint32_t maxHints) noexcept;

/// The default deposit: the second quick pick, else the minimum. TODO(billing): the row's default_deposit is
/// ignored (bug B21); kept.
std::int64_t defaultDepositOf(const std::vector<billing_api::CentsOrZero>& adaptedHints, std::int64_t minDeposit) noexcept;

/// The minimum withdrawal: the step for as many withdrawals as the player finished (the last step past the
/// end); 0 without steps (PD:1175-1193).
std::int64_t minWithdrawalOf(const std::vector<billing_api::CentsOrZero>& steps, std::uint64_t finishedWithdrawals) noexcept;

/// One cashier entry: the deposit bounds (the maximum lowered to what the player's deposit limit leaves; all
/// three zero when the maximum falls below the minimum), the withdrawal bounds (the same), the fees and the
/// quick picks. TODO(account_service): the deposit promo (today's additional_data.deposit_promo, which listing
/// the cashier may also create, GE:266-276) is account_service's; deposit_promo is left out.
CashierProvider cashierProvider(const PaymentProviderData& provider,
                                const ProviderHintsData& hints,
                                const std::optional<Funds>& trafficMinimum,
                                std::int64_t depositLimitRemaining,
                                std::uint64_t finishedWithdrawals,
                                const FundsOrZero& depositFee,
                                std::uint32_t maxHints) noexcept;

} // namespace billing::cashier
