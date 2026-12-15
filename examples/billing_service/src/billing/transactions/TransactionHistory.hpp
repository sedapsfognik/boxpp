#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/TransactionPage.hpp"
#include "generated/cpp/models/TransactionReport.hpp"
#include "generated/cpp/models/requests/TransactionSearch.hpp"
#include "generated/cpp/types/PlayerId.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::transactions
{

/// Today's POST /public/transactions (requestTransactions, GE:809-859): a page of the player's payments at their
/// latest status, newest first (10 by default, at most transactions_history_max_count), the time bounds on each
/// payment's first row (none by default), the statuses on its latest.
Outcome<TransactionPage> transactionPage(Billing& billing, const billing_api::PlayerId& player, const TransactionSearch& search) noexcept;

/// Today's POST /public/transactions/formatted (requestFormattedTransactions, GE:861-921): the same search as CSV,
/// its limit at most transactions_report_limit, the time bounds by default the last
/// default_request_transactions_period_in_days days.
Outcome<TransactionReport> transactionReport(Billing& billing, const billing_api::PlayerId& player, const TransactionSearch& search) noexcept;

} // namespace billing::transactions
