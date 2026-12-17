#include "billing/transactions/PaymentGroups.hpp"

#include "billing/transactions/TransactionTypeSets.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <utility>

#include <spdlog/spdlog.h>

namespace billing::transactions
{

std::vector<PaymentTransactionData> latestOfPayments(const std::vector<PaymentTransactionData>& rows,
                                                     const std::optional<std::chrono::system_clock::time_point>& from,
                                                     const std::optional<std::chrono::system_clock::time_point>& to,
                                                     const std::vector<billing_api::TransactionType>& statuses) noexcept
{
  // uuid → (its first row, its latest row)
  std::map<std::string, std::pair<const PaymentTransactionData*, const PaymentTransactionData*>> payments;
  for (const PaymentTransactionData& row : rows)
  {
    const auto found = payments.find(row.uuid().value());
    if (found == payments.end())
    {
      payments.emplace(row.uuid().value(), std::make_pair(&row, &row));
      continue;
    }

    if (row.id().value() < found->second.first->id().value())
    {
      found->second.first = &row;
    }

    if (row.id().value() > found->second.second->id().value())
    {
      found->second.second = &row;
    }
  }

  std::vector<PaymentTransactionData> latest;
  for (const auto& [uuid, ends] : payments)
  {
    const std::chrono::system_clock::time_point started = ends.first->created_at();
    if ((from && started < *from) || (to && started > *to) || !isOneOf(ends.second->type_id(), statuses))
    {
      continue;
    }

    latest.push_back(*ends.second);
  }

  std::sort(latest.begin(),
            latest.end(),
            [](const PaymentTransactionData& first, const PaymentTransactionData& second)
            {
              return first.id().value() > second.id().value();
            });

  return latest;
}

std::vector<billing_api::TransactionType> searchedStatuses(const std::vector<billing_api::TransactionType>& asked) noexcept
{
  const std::vector<billing_api::TransactionType> reportable = reportableTypes();
  std::vector<billing_api::TransactionType> kept;
  std::string dropped;
  for (const billing_api::TransactionType type : asked)
  {
    if (isOneOf(type, reportable))
    {
      kept.push_back(type);
      continue;
    }

    dropped += billing_api::toStringStd(type) + " ";
  }

  if (!dropped.empty())
  {
    spdlog::warn("[billing] unknown transaction statuses, skipping: {}", dropped);
  }

  return kept.empty() ? reportable : kept;
}

} // namespace billing::transactions
