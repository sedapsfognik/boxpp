#include "billing/transactions/TransactionReads.hpp"

#include "BillingService.hpp"
#include "billing/core/Failures.hpp"
#include "billing/storage/BillingStorage.hpp"
#include "billing/transactions/TransactionViews.hpp"

#include <vector>

namespace billing::transactions
{

boxpp::Outcome<TransactionView> transaction(BillingService& billing, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::Outcome<std::vector<PaymentTransactionData>> rows = boxpp::Outcome<std::vector<PaymentTransactionData>>::of(billing.storage().history(uuid));
  if (!rows.ok())
  {
    return boxpp::Outcome<TransactionView>::fail(*rows.failure);
  }

  // The history is oldest first: the last row that isn't a bonus (GE:543-558).
  for (auto row = rows.value->rbegin(); row != rows.value->rend(); ++row)
  {
    if (row->type_id() != billing_api::TransactionType::InstantFixedDepositBonus)
    {
      return boxpp::Outcome<TransactionView>::of(transactionView(*row, true));
    }
  }

  // TODO(billing): today a 400 with code 0 (GE:560-563); here the endpoint's 404.
  return boxpp::Outcome<TransactionView>::fail(notFound("could not find transaction for transactionUuid: " + uuid.value()));
}

} // namespace billing::transactions
