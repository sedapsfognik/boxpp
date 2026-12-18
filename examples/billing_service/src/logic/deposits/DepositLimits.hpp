#pragma once

#include "generated/cpp/enums/LimitCheckResult.hpp"
#include "generated/cpp/models/Funds.hpp"
#include "generated/cpp/models/account/LimitCheckAnswer.hpp"
#include "generated/cpp/models/core/DepositLimitVerdict.hpp"
#include "generated/cpp/models/settings/GlobalLimitSettings.hpp"
#include "generated/cpp/models/storage/GlobalLimitUsageData.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::deposits
{

// The deposit limit checks of today's BalanceController::checkLimits for DepositRequestByPlayer
// (BC:2708-2775; docs/source-notes/00-core-deposit-flow.md §5.4): each check's verdict, and the one that
// decides. account_service's part (Ludoman, the player's own limits) comes as its LimitCheckAnswer.

/// Whether a result refuses outright, so it decides at once (today's isCriticalFailCode): anything but Updated,
/// a Partially… result and MandatoryWithdrawalRemainderLimitCrossed.
bool isCriticalFailure(billing_api::LimitCheckResult result) noexcept;

/// The traffic strategy's minimum deposit (BC:2720-2729): a deposit below it in the same money config is
/// refused, allowing 0. std::nullopt when it doesn't refuse. TODO(billing): the minimum is in the base currency
/// and compared only within the same money config (today's rule); kept.
std::optional<DepositLimitVerdict> getTrafficMinimumLimit(const std::optional<Funds>& minimum, const Funds& requested) noexcept;

/// The provider's bounds for the player's currency (BC:3316-3325, 3376-3394): below the minimum allows 0, above
/// the maximum allows the maximum (a partial result, which still refuses a deposit). No hints row is
/// FailedInternally with no crossed limit.
DepositLimitVerdict getPspLimit(const std::optional<PspHintsData>& hints, std::int64_t requested) noexcept;

/// account_service's answer as a verdict. TODO(account_service): LimitCheckAnswer doesn't say which limit it
/// crossed; the allowed amount stands for it in the refusal's text (today: the crossed limit's Funds).
DepositLimitVerdict getAccountLimit(const LimitCheckAnswer& answer) noexcept;

/// The global deposit limits (BC:3276-3313): for each configured window, the limit minus the approved deposits
/// in it and every pending one; a window with nothing left refuses outright, else the smallest remainder
/// decides: more than requested is Updated, the rest a partial result allowing the remainder. std::nullopt
/// when no limit is configured. TODO(billing): review — changed from today: no configured limit crashed
/// (min_element of nothing dereferenced, bug B22); here it checks nothing.
std::optional<DepositLimitVerdict> getGlobalDepositLimit(const GlobalLimitSettings& limits,
                                                         const GlobalLimitUsageData& daily,
                                                         const GlobalLimitUsageData& weekly,
                                                         const GlobalLimitUsageData& monthly,
                                                         std::int64_t requested) noexcept;

/// The verdict that decides, in today's order: a Ludoman refusal, the traffic minimum, then the first critical
/// failure of the provider's bounds, the player's limits and the global limits; else the one allowing the least
/// (the first of equals), starting from Updated with the whole amount.
DepositLimitVerdict decideDepositLimits(std::int64_t requested,
                                        const DepositLimitVerdict& account,
                                        const std::optional<DepositLimitVerdict>& traffic,
                                        const DepositLimitVerdict& psp,
                                        const std::optional<DepositLimitVerdict>& global) noexcept;

/// Today's refusal text when the verdict allows less than requested (DA:351-354): "request failed due to
/// deposit limit[<result> -> <crossed limit>], requested: N, allowed: M"; std::nullopt when it allows the
/// deposit. A refusal without a crossed limit is Internal: today's Funds::toString threw on the empty Funds
/// (a 500 without a failure row); kept.
boxpp::ServiceResult<std::optional<std::string>> getRefusalText(const DepositLimitVerdict& decided, const Funds& requested) noexcept;

} // namespace billing::deposits
