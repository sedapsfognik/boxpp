#pragma once

#include "generated/cpp/models/TransactionPage.hpp"
#include "generated/cpp/models/TransactionReport.hpp"
#include "generated/cpp/models/requests/TransactionSearch.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::transactions
{

/// Today's POST /public/transactions (requestTransactions, GE:809-859): a page of the player's payments at their
/// latest status, newest first (10 by default, at most transactions_history_max_count), the time bounds on each
/// payment's first row (none by default), the statuses on its latest.
boxpp::ServiceResult<TransactionPage> transactionPage(BillingService& billing, const billing_api::PlayerId& player, const TransactionSearch& search) noexcept;

/// Today's POST /public/transactions/formatted (requestFormattedTransactions, GE:861-921): the same search as CSV,
/// its limit at most transactions_report_limit, the time bounds by default the last
/// default_request_transactions_period_in_days days.
boxpp::ServiceResult<TransactionReport>
transactionReport(BillingService& billing, const billing_api::PlayerId& player, const TransactionSearch& search) noexcept;

} // namespace billing::transactions
