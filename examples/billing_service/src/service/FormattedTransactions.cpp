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

boxpp::ServiceResult<TransactionReport> BillingService::formattedTransactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  const std::uint32_t limitMax = settings().transactions_report_limit();
  if (const std::optional<boxpp::ServiceError> refused = reportLimitRefusal(search, limitMax))
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(as400Or503(*refused));
  }

  const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();

  const std::chrono::system_clock::time_point defaultFrom =
    now - std::chrono::seconds(static_cast<std::int64_t>(settings().default_request_transactions_period_in_days()) * 86400);

  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> from = billing::transactions::searchBound(search.from(), false, defaultFrom);
  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> to   = billing::transactions::searchBound(search.to(), true, now);
  if (!from.ok() || !to.ok())
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(as400Or503(from.ok() ? *to.error : *from.error));
  }

  if (const std::optional<boxpp::ServiceError> refused = billing::transactions::timeRangeRefusal(*from.value, *to.value))
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(as400Or503(*refused));
  }

  logDroppedStatuses(search);
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = storage().allPlayerRows(player);
  if (!rows.ok())
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(as400Or503(boxpp::asServiceError(boxpp::errorOf(rows))));
  }

  return boxpp::ServiceResult<TransactionReport>::of(transactionReportOf(*rows.value, search, *from.value, *to.value, limitMax));
}

std::optional<boxpp::ServiceError> BillingService::reportLimitRefusal(const TransactionSearch& search, const std::uint32_t limitMax) noexcept
{
  // TODO(billing): today RequestTransactionsErrorCode::MaximumTransactionLimitFailed, an enum billing doesn't have;
  // the 400 carries no code.
  return billing::transactions::searchedLimit(search) > limitMax
           ? std::optional<boxpp::ServiceError>(billing::badRequest("maximum transactions limit is: " + std::to_string(limitMax)))
           : std::nullopt;
}

TransactionReport BillingService::transactionReportOf(const std::vector<PaymentTransactionData>& rows,
                                                      const TransactionSearch& search,
                                                      const std::optional<std::chrono::system_clock::time_point>& from,
                                                      const std::optional<std::chrono::system_clock::time_point>& to,
                                                      const std::uint32_t limitMax) noexcept
{
  // TODO(billing): review — changed from today: today's formatter iterates the {data, meta} answer instead of its
  // data array and calls value() on an array, which throws: the formatted report always answers 500 (GE:495-528,
  // 913-916). Here it formats the page as that code means to.
  const std::vector<PaymentTransactionData> latest =
    billing::transactions::latestOfPayments(rows, from, to, billing::transactions::searchedStatuses(search.statuses()));

  const std::vector<TransactionView> views = billing::transactions::pageOf(
    latest, billing::transactions::searchedOffset(search), std::min<std::uint64_t>(billing::transactions::searchedLimit(search), limitMax));

  return billing::expectValid(TransactionReportValidator::create({.report = billing::transactions::transactionsCsv(views)}), "TransactionReport");
}
