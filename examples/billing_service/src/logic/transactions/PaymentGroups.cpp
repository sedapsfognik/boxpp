#include "logic/transactions/PaymentGroups.hpp"

#include "logic/transactions/TransactionTypeSets.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <utility>

namespace billing::transactions
{

std::vector<PaymentTransactionData> getLatestOfPayments(const std::vector<PaymentTransactionData>& rows,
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
    const std::chrono::system_clock::time_point createdAt = ends.first->createdAt();
    if ((from && createdAt < *from) || (to && createdAt > *to) || !isOneOf(ends.second->typeId(), statuses))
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

std::vector<billing_api::TransactionType> getSearchedStatuses(const std::vector<billing_api::TransactionType>& asked) noexcept
{
  const std::vector<billing_api::TransactionType> reportableTypes = getReportableTypes();
  std::vector<billing_api::TransactionType> kept;
  for (const billing_api::TransactionType type : asked)
  {
    if (isOneOf(type, reportableTypes))
    {
      kept.push_back(type);
    }
  }

  return kept.empty() ? reportableTypes : kept;
}

std::vector<billing_api::TransactionType> getDroppedStatuses(const std::vector<billing_api::TransactionType>& asked) noexcept
{
  const std::vector<billing_api::TransactionType> reportableTypes = getReportableTypes();
  std::vector<billing_api::TransactionType> dropped;
  for (const billing_api::TransactionType type : asked)
  {
    if (!isOneOf(type, reportableTypes))
    {
      dropped.push_back(type);
    }
  }

  return dropped;
}

} // namespace billing::transactions
