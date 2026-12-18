#include "logic/transactions/ReportCsv.hpp"

#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "logic/money/Amounts.hpp"

#include <cstdint>
#include <map>

namespace billing::transactions
{

namespace
{

// A non-negative number with leading zeros up to `width` digits.
std::string padded(std::int64_t value, std::uint64_t width) noexcept
{
  const std::string digits = std::to_string(value);
  return digits.size() >= width ? digits : std::string(width - digits.size(), '0') + digits;
}

} // namespace

std::string getUtcTimestampText(std::chrono::system_clock::time_point time) noexcept
{
  const std::chrono::sys_time<std::chrono::microseconds> micros = std::chrono::floor<std::chrono::microseconds>(time);
  const std::chrono::sys_days day                               = std::chrono::floor<std::chrono::days>(micros);
  const std::chrono::year_month_day calendar{day};
  const std::chrono::hh_mm_ss<std::chrono::microseconds> clock{micros - day};
  // The calendar types give the standard library's own integer types (a library boundary).
  const std::int64_t year  = static_cast<int>(calendar.year());
  const std::int64_t month = static_cast<unsigned>(calendar.month());
  const std::int64_t date  = static_cast<unsigned>(calendar.day());
  return padded(year, 4) + "-" + padded(month, 2) + "-" + padded(date, 2) + " " + padded(clock.hours().count(), 2) + ":" + padded(clock.minutes().count(), 2) +
         ":" + padded(clock.seconds().count(), 2) + "." + padded(clock.subseconds().count(), 6);
}

std::string getReportTypeName(billing_api::TransactionType type) noexcept
{
  return type == billing_api::TransactionType::DepositLinkExpired ? std::string("ExpireDepositLink") : billing_api::toStringStd(type);
}

std::string getTransactionsCsv(const std::vector<TransactionView>& views) noexcept
{
  std::map<std::string, std::vector<const TransactionView*>> groups;
  for (const TransactionView& view : views)
  {
    const auto found = groups.find(view.uuid().value());
    if (found == groups.end())
    {
      groups.emplace(view.uuid().value(), std::vector<const TransactionView*>{&view});
      continue;
    }

    found->second.push_back(&view);
  }

  std::string csv = "UUID,TYPE,PAYMENT PROVIDER,CURRENCY,AMOUNT,TIMESTAMP(UTC)\n";
  for (const auto& [uuid, group] : groups)
  {
    for (const TransactionView* const view : group)
    {
      csv += view->uuid().value() + "," + getReportTypeName(view->type_id()) + "," + view->psp() + "," + billing_api::toStringStd(view->currency_id()) + "," +
             money::getDecimalText(view->amount().value()) + "," + getUtcTimestampText(view->date()) + "\n";
    }

    csv += "\n";
  }

  return csv;
}

} // namespace billing::transactions
