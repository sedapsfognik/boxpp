#pragma once

#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/TransactionView.hpp"

#include <chrono>
#include <string>
#include <vector>

namespace billing::transactions
{

// The formatted transaction report (today's transactionsJsonToString, GE:495-528).

/// A time as today's timestampToString writes it (UT:54-57, date::format "%F %R:%OS" of a time in
/// microseconds): "2024-05-01 12:34:56.000000", UTC.
std::string getUtcTimestampText(std::chrono::system_clock::time_point time) noexcept;

/// A status as today's TransactionTypeTools::toString names it: the enum's name, but DepositLinkExpired is
/// "ExpireDepositLink" (TT:174).
std::string getReportTypeName(billing_api::TransactionType type) noexcept;

/// The CSV: the header line UUID,TYPE,PAYMENT PROVIDER,CURRENCY,AMOUNT,TIMESTAMP(UTC), then the views grouped by
/// uuid (in the uuids' text order), each group's lines followed by an empty line; the amount as "%.2f" of major
/// units.
std::string getTransactionsCsv(const std::vector<TransactionView>& views) noexcept;

} // namespace billing::transactions
