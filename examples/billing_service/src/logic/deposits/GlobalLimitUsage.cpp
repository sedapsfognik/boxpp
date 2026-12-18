#include "logic/deposits/GlobalLimitUsage.hpp"

#include "generated/cpp/models/storage/GlobalLimitUsageDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/deposits/CentsValues.hpp"
#include "logic/transactions/TransactionTypeSets.hpp"

#include <cstdint>
#include <map>
#include <string>

namespace billing::deposits
{

namespace
{

bool inMoneyConfig(const PaymentTransactionData& row, const MoneyConfig& moneyConfig) noexcept
{
  return row.money_type_id() == moneyConfig.money_type_id() && row.currency_id() == moneyConfig.currency_id();
}

} // namespace

std::chrono::system_clock::duration getWindowLength(billing_api::GlobalLimitWindow window) noexcept
{
  switch (window)
  {
    case billing_api::GlobalLimitWindow::Daily:
      return std::chrono::days(1);
    case billing_api::GlobalLimitWindow::Weekly:
      return std::chrono::days(7);
    case billing_api::GlobalLimitWindow::Monthly:
      return std::chrono::days(31);
    case billing_api::GlobalLimitWindow::Invalid:
      return std::chrono::days(0);
  }

  return std::chrono::days(0);
}

GlobalLimitUsageData getGlobalLimitUsage(const std::vector<PaymentTransactionData>& depositRows,
                                         const MoneyConfig& moneyConfig,
                                         std::chrono::system_clock::time_point since) noexcept
{
  const std::vector<billing_api::TransactionType> deposits = transactions::getDepositTypes();
  const std::vector<billing_api::TransactionType> pending  = transactions::getPendingDepositTypes();
  std::int64_t approved                                    = 0;
  // The latest deposit row of each payment in the money config (BS:271-279: MAX(id) GROUP BY uuid).
  std::map<std::string, const PaymentTransactionData*> latest;
  for (const PaymentTransactionData& row : depositRows)
  {
    if (!inMoneyConfig(row, moneyConfig) || !transactions::isOneOf(row.type_id(), deposits))
    {
      continue;
    }

    if (row.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider && row.created_at() > since)
    {
      approved += row.amount().value();
    }

    const auto found = latest.find(row.uuid().value());
    if (found == latest.end() || found->second->id().value() < row.id().value())
    {
      latest.insert_or_assign(row.uuid().value(), &row);
    }
  }

  std::int64_t pendingTotal = 0;
  for (const auto& [uuid, row] : latest)
  {
    if (transactions::isOneOf(row->type_id(), pending))
    {
      pendingTotal += row->amount().value();
    }
  }

  return expectValid(GlobalLimitUsageDataValidator::create({
                       .approved = getAnyCents(approved),
                       .pending  = getAnyCents(pendingTotal),
                     }),
                     "GlobalLimitUsageData");
}

} // namespace billing::deposits
