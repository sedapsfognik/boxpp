#pragma once

#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <chrono>
#include <optional>
#include <vector>

namespace billing::transactions
{

/// A player's payments as today's transaction list finds them (getTransactionsJson, GE:358-470): the player's
/// rows grouped by uuid, each payment its first (lowest id) and latest (highest id) row; the time bounds apply to
/// the first row's time, the statuses to the latest row's type. The latest rows that pass, highest id first.
std::vector<PaymentTransactionData> getLatestOfPayments(const std::vector<PaymentTransactionData>& rows,
                                                        const std::optional<std::chrono::system_clock::time_point>& from,
                                                        const std::optional<std::chrono::system_clock::time_point>& to,
                                                        const std::vector<billing_api::TransactionType>& statuses) noexcept;

/// The statuses a search asks for, as today's list takes them (GE:369-399): only reportable types count (the
/// rest are dropped, getDroppedStatuses, which today's code logs as a warning); none left means every reportable type.
std::vector<billing_api::TransactionType> getSearchedStatuses(const std::vector<billing_api::TransactionType>& asked) noexcept;

/// The statuses of a search that aren't reportable, which getSearchedStatuses drops.
std::vector<billing_api::TransactionType> getDroppedStatuses(const std::vector<billing_api::TransactionType>& asked) noexcept;

} // namespace billing::transactions
