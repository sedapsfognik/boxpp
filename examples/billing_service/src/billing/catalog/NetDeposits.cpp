#include "billing/catalog/NetDeposits.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/models/NetDepositValidator.hpp"

#include <chrono>
#include <cstdint>
#include <optional>

namespace billing::catalog
{

NetDeposit netDepositOf(const std::vector<PaymentTransactionData>& rows, const NetDepositQuery& query) noexcept
{
  std::int64_t sum = 0;
  std::optional<std::chrono::system_clock::time_point> from;
  std::optional<std::chrono::system_clock::time_point> to;
  for (const PaymentTransactionData& row : rows)
  {
    const bool counted = (row.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider ||
                          row.type_id() == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider) &&
                         row.money_type_id() == query.money_type_id() && row.currency_id() == query.currency_id();
    if (!counted)
    {
      continue;
    }
    sum += row.amount().value();
    from = !from || row.created_at() < *from ? row.created_at() : *from;
    to   = !to || row.created_at() > *to ? row.created_at() : *to;
  }
  return expectValid(NetDepositValidator::create(NetDeposit::Fields{
                       .value = deposits::anyCents(sum),
                       .from  = from,
                       .to    = to,
                     }),
                     "NetDeposit");
}

Outcome<NetDeposit> netDeposit(Billing& billing, const NetDepositQuery& query) noexcept
{
  // TODO(billing): today one SUM/MIN/MAX query (GE:1298-1310); here the player's rows of the two types are read
  // and summed.
  const Outcome<std::vector<PaymentTransactionData>> rows = billing.storage().read<std::vector<PaymentTransactionData>>(
    [&query](BillingTx& tx)
    {
      return storage::playerRows(tx,
                                 query.player_id(),
                                 {
                                   billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider,
                                   billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
                                 },
                                 std::nullopt);
    });
  if (!rows.ok())
  {
    return Outcome<NetDeposit>::fail(*rows.failure);
  }
  return Outcome<NetDeposit>::of(netDepositOf(*rows.value, query));
}

} // namespace billing::catalog
