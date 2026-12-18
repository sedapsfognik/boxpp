#pragma once

#include "generated/cpp/models/TransactionView.hpp"
#include "generated/cpp/models/requests/TransactionSearch.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/types/DateText.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::transactions
{

// What the transaction list and its CSV report share about a search (getTransactionsJson, GE:358-493).

/// A search's day bound: the day's start, or its end when `end`; `otherwise` when the search names no day. A
/// day that isn't a date is a BadRequest. TODO(billing): today an impossible date is read by std::get_time into
/// whatever mktime makes of it (UT:59-65); here it is a 400.
boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>>
getBound(const std::optional<billing_api::DateText>& day, bool end, const std::optional<std::chrono::system_clock::time_point>& otherwise) noexcept;

/// A time range that ends before it starts is a BadRequest. TODO(billing): today
/// RequestTransactionsErrorCode::InvalidTimerange, an enum billing doesn't have; the 400 carries no code.
std::optional<boxpp::ServiceError> getTimeRangeRefusal(const std::optional<std::chrono::system_clock::time_point>& from,
                                                       const std::optional<std::chrono::system_clock::time_point>& to) noexcept;

/// The search's limit, 10 when it names none.
std::uint64_t getSearchedLimit(const TransactionSearch& search) noexcept;

/// The search's offset, 0 when it names none.
std::uint64_t getSearchedOffset(const TransactionSearch& search) noexcept;

/// The views of `latest` from `offset`, at most `limit` (the list's rows, no failure reason).
std::vector<TransactionView> getPage(const std::vector<PaymentTransactionData>& latest, std::uint64_t offset, std::uint64_t limit) noexcept;

} // namespace billing::transactions
