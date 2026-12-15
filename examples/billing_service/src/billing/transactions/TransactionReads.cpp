#include "billing/transactions/TransactionReads.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/Failures.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/transactions/TransactionViews.hpp"

#include <vector>

namespace billing::transactions
{

Outcome<TransactionView> transaction(Billing& billing, const boxpp::Uuid& uuid) noexcept
{
  const Outcome<std::vector<PaymentTransactionData>> rows = billing.storage().read<std::vector<PaymentTransactionData>>(
    [&uuid](BillingTx& tx)
    {
      return storage::history(tx, uuid);
    });
  if (!rows.ok())
  {
    return Outcome<TransactionView>::fail(*rows.failure);
  }
  // The history is oldest first: the last row that isn't a bonus (GE:543-558).
  for (auto row = rows.value->rbegin(); row != rows.value->rend(); ++row)
  {
    if (row->type_id() != billing_api::TransactionType::InstantFixedDepositBonus)
    {
      return Outcome<TransactionView>::of(transactionView(*row, true));
    }
  }
  // TODO(billing): today a 400 with code 0 (GE:560-563); here the endpoint's 404.
  return Outcome<TransactionView>::fail(notFound("could not find transaction for transactionUuid: " + uuid.value()));
}

} // namespace billing::transactions
