#pragma once

#include "generated/cpp/enums/GlobalLimitWindow.hpp"
#include "generated/cpp/models/MoneyConfig.hpp"
#include "generated/cpp/models/storage/GlobalLimitUsageData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <chrono>
#include <vector>

namespace billing::deposits
{

// How much of a money config a player moved against the global deposit limits (today's
// BalanceStorageMysqlImpl::getTotalTransactionsSince and getPendingDepositRequestsTotal, BS:252-285).

/// A global limit's rolling window: 1, 7 and 31 days back from now (SET:355-358); 0 for Invalid.
std::chrono::system_clock::duration getWindowLength(billing_api::GlobalLimitWindow window) noexcept;

/// From a player's deposit rows (any order): the approved deposits in `moneyConfig` written after `since`, and
/// the deposits in `moneyConfig` whose latest deposit row leaves them pending, of all time. TODO(billing): the
/// pending part has no window, so a deposit left pending counts against every limit forever (today's rule,
/// BS:267-285; nuance 3); kept.
GlobalLimitUsageData getGlobalLimitUsage(const std::vector<PaymentTransactionData>& depositRows,
                                         const MoneyConfig& moneyConfig,
                                         std::chrono::system_clock::time_point since) noexcept;

} // namespace billing::deposits
