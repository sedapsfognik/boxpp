#include "generated/cpp/models/TransactionReportValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/transactions/PaymentGroups.hpp"
#include "logic/transactions/ReportCsv.hpp"
#include "logic/transactions/TransactionSearches.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's POST /public/transactions/formatted (requestFormattedTransactions, GE:861-921): the same search as CSV,
// its limit at most transactions_report_limit, the time bounds by default the last
// default_request_transactions_period_in_days days. A refusal answers 400, a database that failed 503.

boxpp::ServiceResult<TransactionReport> BillingService::getFormattedTransactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  const std::uint32_t transactionsReportLimit = getSettings().transactionsReportLimit();
  TRY(getReportLimitRefusal(search, transactionsReportLimit));

  const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();

  const std::chrono::system_clock::time_point defaultFrom =
    now - std::chrono::seconds(static_cast<std::int64_t>(getSettings().defaultRequestTransactionsPeriodInDays()) * 86400);

  const auto fromBound = TRY(billing::transactions::getBound(search.from(), false, defaultFrom));
  const auto toBound   = TRY(billing::transactions::getBound(search.to(), true, now));

  TRY(billing::transactions::getTimeRangeRefusal(fromBound, toBound));

  logDroppedStatuses(search);
  const auto allPlayerRows = TRY(getStorage().getAllPlayerRows(player));

  return boxpp::ServiceResult<TransactionReport>::of(getTransactionReport(allPlayerRows, search, fromBound, toBound, transactionsReportLimit));
}

std::optional<boxpp::ServiceError> BillingService::getReportLimitRefusal(const TransactionSearch& search, const std::uint32_t limitMax) noexcept
{
  // TODO(billing): today RequestTransactionsErrorCode::MaximumTransactionLimitFailed, an enum billing doesn't have;
  // the 400 carries no code.
  return billing::transactions::getSearchedLimit(search) > limitMax
           ? std::optional<boxpp::ServiceError>(billing::badRequest("maximum transactions limit is: " + std::to_string(limitMax)))
           : std::nullopt;
}

TransactionReport BillingService::getTransactionReport(const std::vector<PaymentTransactionData>& rows,
                                                       const TransactionSearch& search,
                                                       const std::optional<std::chrono::system_clock::time_point>& from,
                                                       const std::optional<std::chrono::system_clock::time_point>& to,
                                                       const std::uint32_t limitMax) noexcept
{
  // TODO(billing): review — changed from today: today's formatter iterates the {data, meta} answer instead of its
  // data array and calls value() on an array, which throws: the formatted report always answers 500 (GE:495-528,
  // 913-916). Here it formats the page as that code means to.
  const std::vector<PaymentTransactionData> latest =
    billing::transactions::getLatestOfPayments(rows, from, to, billing::transactions::getSearchedStatuses(search.statuses()));

  const std::vector<TransactionView> views = billing::transactions::getPage(
    latest, billing::transactions::getSearchedOffset(search), std::min<std::uint64_t>(billing::transactions::getSearchedLimit(search), limitMax));

  return billing::expectValid(TransactionReportValidator::create({.report = billing::transactions::getTransactionsCsv(views)}), "TransactionReport");
}
