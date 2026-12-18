#include "logic/transactions/TransactionSearches.hpp"

#include "logic/core/ServiceErrors.hpp"
#include "logic/transactions/ReportDays.hpp"
#include "logic/transactions/TransactionViews.hpp"

#include <algorithm>

namespace billing::transactions
{

boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>>
getBound(const std::optional<billing_api::DateText>& day, const bool end, const std::optional<std::chrono::system_clock::time_point>& otherwise) noexcept
{
  if (!day)
  {
    return boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>>::of(otherwise);
  }

  const std::optional<std::chrono::system_clock::time_point> time = end ? getDayEnd(*day) : getDayStart(*day);
  if (!time)
  {
    return boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>>::ofError(badRequest("not a date: " + day->value()));
  }

  return boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>>::of(time);
}

std::optional<boxpp::ServiceError> getTimeRangeRefusal(const std::optional<std::chrono::system_clock::time_point>& from,
                                                       const std::optional<std::chrono::system_clock::time_point>& to) noexcept
{
  return from && to && *from > *to ? std::optional<boxpp::ServiceError>(badRequest("'time_from' is greater than 'time_to'")) : std::nullopt;
}

std::uint64_t getSearchedLimit(const TransactionSearch& search) noexcept
{
  return search.limit() ? search.limit()->value() : 10;
}

std::uint64_t getSearchedOffset(const TransactionSearch& search) noexcept
{
  return search.offset() ? search.offset()->value() : 0;
}

std::vector<TransactionView> getPage(const std::vector<PaymentTransactionData>& latest, const std::uint64_t offset, const std::uint64_t limit) noexcept
{
  std::vector<TransactionView> views;
  const std::uint64_t total = static_cast<std::uint64_t>(latest.size());
  const std::uint64_t end   = std::min(total, offset + limit);
  for (std::uint64_t index = offset; index < end; ++index)
  {
    views.push_back(getTransactionView(latest.at(index), false));
  }

  return views;
}

} // namespace billing::transactions
