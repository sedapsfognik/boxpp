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

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's POST /public/transactions/formatted (requestFormattedTransactions, GE:861-921): the same search as CSV,
// its limit at most transactions_report_limit, the time bounds by default the last
// default_request_transactions_period_in_days days. A refusal answers 400, a database that failed 503.

boxpp::ServiceResult<TransactionReport> BillingService::getFormattedTransactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  const std::uint32_t transactionsReportLimit = getSettings().transactionsReportLimit();
  if (const std::optional<boxpp::ServiceError> reportLimitRefusal = getReportLimitRefusal(search, transactionsReportLimit))
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(as400Or503(*reportLimitRefusal));
  }

  const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();

  const std::chrono::system_clock::time_point defaultFrom =
    now - std::chrono::seconds(static_cast<std::int64_t>(getSettings().defaultRequestTransactionsPeriodInDays()) * 86400);

  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> from = billing::transactions::getBound(search.from(), false, defaultFrom);
  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> to   = billing::transactions::getBound(search.to(), true, now);
  if (!from.ok() || !to.ok())
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(as400Or503(from.ok() ? *to.error : *from.error));
  }

  if (const std::optional<boxpp::ServiceError> refused = billing::transactions::getTimeRangeRefusal(*from.value, *to.value))
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(as400Or503(*refused));
  }

  logDroppedStatuses(search);
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> allPlayerRows = getStorage().getAllPlayerRows(player);
  if (!allPlayerRows.ok())
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(as400Or503(boxpp::asServiceError(boxpp::errorOf(allPlayerRows))));
  }

  return boxpp::ServiceResult<TransactionReport>::of(getTransactionReport(*allPlayerRows.value, search, *from.value, *to.value, transactionsReportLimit));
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
