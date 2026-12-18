#pragma once

#include "generated/cpp/enums/TransactionType.hpp"

#include <vector>

namespace billing::transactions
{

// The groups of status types today's code queries by (account_service's TransactionTypeTools and
// BalanceStorageMysqlImpl), payment types only.

/// Every deposit status (today's getDepositTransactionTypes, TT:24-49).
std::vector<billing_api::TransactionType> getDepositTypes() noexcept;

/// The latest statuses that leave a deposit pending: it counts against every global deposit limit
/// (today's getPendingDepositTransactionTypes, BS:19-31).
std::vector<billing_api::TransactionType> getPendingDepositTypes() noexcept;

/// The statuses a player's transaction list shows (today's getReportableTransactionTypes, TT:93-155, without
/// the non-payment ones billing doesn't keep).
std::vector<billing_api::TransactionType> getReportableTypes() noexcept;

/// Whether `type` is one of `types`.
bool isOneOf(billing_api::TransactionType type, const std::vector<billing_api::TransactionType>& types) noexcept;

} // namespace billing::transactions
