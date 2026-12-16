#include "billing/transactions/TransactionHistory.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/storage/BillingStorage.hpp"
#include "billing/transactions/PaymentGroups.hpp"
#include "billing/transactions/ReportCsv.hpp"
#include "billing/transactions/ReportDays.hpp"
#include "billing/transactions/TransactionViews.hpp"
#include "generated/cpp/models/TransactionPageValidator.hpp"
#include "generated/cpp/models/TransactionReportValidator.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::transactions
{

namespace
{

std::uint64_t searchedLimit(const TransactionSearch& search) noexcept
{
  return search.limit() ? search.limit()->value() : 10;
}

std::uint64_t searchedOffset(const TransactionSearch& search) noexcept
{
  return search.offset() ? search.offset()->value() : 0;
}

// A search's day bound, or the default when it names none; std::nullopt inside when the day isn't a date.
boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>>
bound(const std::optional<billing_api::DateText>& day, bool end, const std::optional<std::chrono::system_clock::time_point>& otherwise) noexcept
{
  if (!day)
  {
    return boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>>::of(otherwise);
  }

  const std::optional<std::chrono::system_clock::time_point> time = end ? dayEnd(*day) : dayStart(*day);
  if (!time)
  {
    // TODO(billing): today an impossible date is read by std::get_time into whatever mktime makes of it
    // (UT:59-65); here it is a 400.
    return boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>>::ofError(badRequest("not a date: " + day->value()));
  }

  return boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>>::of(time);
}

// The searched payments at their latest rows, newest first, and how many there are; the page from `offset`,
// at most `limit` (getTransactionsJson, GE:358-493).
boxpp::ServiceResult<std::vector<PaymentTransactionData>> searched(BillingService& billing,
                                                                   const billing_api::PlayerId& player,
                                                                   const TransactionSearch& search,
                                                                   const std::optional<std::chrono::system_clock::time_point>& from,
                                                                   const std::optional<std::chrono::system_clock::time_point>& to) noexcept
{
  if (from && to && *from > *to)
  {
    // TODO(billing): today RequestTransactionsErrorCode::InvalidTimerange, an enum billing doesn't have; the 400
    // carries no code.
    return boxpp::ServiceResult<std::vector<PaymentTransactionData>>::ofError(badRequest("'time_from' is greater than 'time_to'"));
  }

  // TODO(billing): today one grouped SQL query pages in the database (GE:401-450); here the player's rows are
  // read and grouped in memory.
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = billing.storage().allPlayerRows(player);
  if (!rows.ok())
  {
    return boxpp::ServiceResult<std::vector<PaymentTransactionData>>::ofError(boxpp::errorOf(rows));
  }

  return boxpp::ServiceResult<std::vector<PaymentTransactionData>>::of(latestOfPayments(*rows.value, from, to, searchedStatuses(search.statuses())));
}

std::vector<TransactionView> pageOf(const std::vector<PaymentTransactionData>& latest, std::uint64_t offset, std::uint64_t limit) noexcept
{
  std::vector<TransactionView> views;
  const std::uint64_t total = static_cast<std::uint64_t>(latest.size());
  const std::uint64_t end   = std::min(total, offset + limit);
  for (std::uint64_t index = offset; index < end; ++index)
  {
    views.push_back(transactionView(latest.at(index), false));
  }

  return views;
}

} // namespace

boxpp::ServiceResult<TransactionPage> transactionPage(BillingService& billing, const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  const std::uint32_t limitMax                                                          = billing.settings().transactions_history_max_count();
  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> from = bound(search.from(), false, std::nullopt);
  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> to   = bound(search.to(), true, std::nullopt);
  if (!from.ok() || !to.ok())
  {
    return boxpp::ServiceResult<TransactionPage>::ofError(from.ok() ? *to.error : *from.error);
  }

  const boxpp::ServiceResult<std::vector<PaymentTransactionData>> latest = searched(billing, player, search, *from.value, *to.value);
  if (!latest.ok())
  {
    return boxpp::ServiceResult<TransactionPage>::ofError(*latest.error);
  }

  const std::uint64_t limit = std::min<std::uint64_t>(searchedLimit(search), limitMax);
  return boxpp::ServiceResult<TransactionPage>::of(expectValid(TransactionPageValidator::create({
                                                                 .data      = pageOf(*latest.value, searchedOffset(search), limit),
                                                                 .total     = static_cast<std::uint64_t>(latest.value->size()),
                                                                 .limit_max = limitMax,
                                                               }),
                                                               "TransactionPage"));
}

boxpp::ServiceResult<TransactionReport>
transactionReport(BillingService& billing, const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  const std::uint32_t limitMax = billing.settings().transactions_report_limit();
  if (searchedLimit(search) > limitMax)
  {
    // TODO(billing): today RequestTransactionsErrorCode::MaximumTransactionLimitFailed, an enum billing doesn't have;
    // the 400 carries no code.
    return boxpp::ServiceResult<TransactionReport>::ofError(badRequest("maximum transactions limit is: " + std::to_string(limitMax)));
  }

  const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
  const std::chrono::system_clock::time_point defaultFrom =
    now - std::chrono::seconds(static_cast<std::int64_t>(billing.settings().default_request_transactions_period_in_days()) * 86400);
  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> from = bound(search.from(), false, defaultFrom);
  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> to   = bound(search.to(), true, now);
  if (!from.ok() || !to.ok())
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(from.ok() ? *to.error : *from.error);
  }

  const boxpp::ServiceResult<std::vector<PaymentTransactionData>> latest = searched(billing, player, search, *from.value, *to.value);
  if (!latest.ok())
  {
    return boxpp::ServiceResult<TransactionReport>::ofError(*latest.error);
  }

  // TODO(billing): review — changed from today: today's formatter iterates the {data, meta} answer instead of its
  // data array and calls value() on an array, which throws: the formatted report always answers 500 (GE:495-528,
  // 913-916). Here it formats the page as that code means to.
  const std::vector<TransactionView> views = pageOf(*latest.value, searchedOffset(search), std::min<std::uint64_t>(searchedLimit(search), limitMax));
  return boxpp::ServiceResult<TransactionReport>::of(expectValid(TransactionReportValidator::create({.report = transactionsCsv(views)}), "TransactionReport"));
}

} // namespace billing::transactions
