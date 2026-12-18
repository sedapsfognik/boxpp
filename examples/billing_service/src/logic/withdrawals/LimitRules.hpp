#pragma once

#include "generated/cpp/enums/LimitCheckResult.hpp"
#include "generated/cpp/enums/WithdrawalErrorCode.hpp"
#include "generated/cpp/models/withdrawals/GlobalAllowance.hpp"
#include "generated/cpp/models/withdrawals/GlobalWindowUsage.hpp"
#include "generated/cpp/models/withdrawals/WithdrawalLimitVerdict.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace billing::withdrawals
{

// The arithmetic of today's withdrawal limit checks (BalanceController::checkLimits for
// WithdrawalRequestByPlayer, BalanceController.cpp:2782-2866, 3211-3440; PlayerData.cpp:1175-1195), on
// values the caller read. Amounts are minor units of the withdrawal's money config.

/// A verdict; `code` is std::nullopt where today's was 0 (InvalidWithdrawalErrorCode: no code).
WithdrawalLimitVerdict getLimitVerdict(billing_api::LimitCheckResult result,
                                       std::int64_t crossedLimit,
                                       std::int64_t corrected,
                                       const std::optional<billing_api::WithdrawalErrorCode>& code) noexcept;

/// A result that ends the check at once (today's isCriticalFailCode): anything but Updated and the
/// Partially…/…Crossed results.
bool isCriticalFail(billing_api::LimitCheckResult result) noexcept;

/// The minimum withdrawal after `completedPayouts` payouts: withdrawal_steps[min(N, size − 1)];
/// std::nullopt when there are no steps.
std::optional<std::int64_t> getMinimumWithdrawal(const std::vector<billing_api::CentsOrZero>& steps, std::uint64_t completedPayouts) noexcept;

/// The provider's bounds (checkPspLimits): below the minimum refused (critical), above the
/// maximum cut to it, else the whole delta; FailedInternally (corrected 0) when the provider has no
/// minimum for the currency. Code WithdrawalPaymentProviderLimitError.
WithdrawalLimitVerdict getPspLimitVerdict(std::int64_t delta, const std::optional<std::int64_t>& minimum, std::int64_t maximum) noexcept;

/// The mandatory remainder of bonus players (checkWithdrawalMandatoryRemainderLimits): nothing unless
/// the player got a sign-up bonus and `available` covers `delta`. The minimum withdrawal is the
/// provider's when the player has deposited, else `minimumWithBonus`; `available` below minimum +
/// `remainder` refuses, a delta above available − remainder is cut to it. FailedInternally when the
/// provider has no minimum. Code WithdrawalMandatoryRemainderLimitError.
std::optional<WithdrawalLimitVerdict> getRemainderVerdict(bool isBonusPlayer,
                                                          std::int64_t available,
                                                          std::int64_t delta,
                                                          bool hasDeposited,
                                                          const std::optional<std::int64_t>& getPspMinimum,
                                                          std::int64_t minimumWithBonus,
                                                          std::int64_t remainder) noexcept;

/// Low balance (checkLowBalanceLimit, partial allowed): nothing when `available` covers `delta`, else
/// cut to `available`. Code WithdrawalLowBalanceLimitError.
std::optional<WithdrawalLimitVerdict> getLowBalanceVerdict(std::int64_t available, std::int64_t delta) noexcept;

/// The global withdrawal limits (checkGlobalWithdrawalLimits): a window with nothing left refuses
/// (critical); else the window with the least left (the first of equals) allows `delta` when more than
/// it is left, else what is left. Nothing when no limit is configured. Code GlobalWithdrawalLimitError.
std::optional<WithdrawalLimitVerdict> getGlobalLimitVerdict(const std::vector<GlobalWindowUsage>& usages, std::int64_t delta) noexcept;

/// What the global limits still allow (getAllowedWithdrawalAmountByGlobalLimits): the smallest
/// limit − total (the first of equals; may be negative); Invalid and the largest i64 without limits.
GlobalAllowance getAllowedByGlobalLimits(const std::vector<GlobalWindowUsage>& usages) noexcept;

/// The verdict that allows the least (the first of equals): the check's answer.
WithdrawalLimitVerdict getSmallestVerdict(const std::vector<WithdrawalLimitVerdict>& verdicts) noexcept;

} // namespace billing::withdrawals
