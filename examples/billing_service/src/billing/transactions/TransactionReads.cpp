#include "billing/transactions/TransactionReads.hpp"

#include "BillingService.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/storage/BillingStorage.hpp"
#include "billing/transactions/TransactionViews.hpp"

#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::transactions
{

boxpp::ServiceResult<TransactionView> transaction(BillingService& billing, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = billing.storage().history(uuid);
  if (!rows.ok())
  {
    return boxpp::ServiceResult<TransactionView>::ofError(boxpp::errorOf(rows));
  }

  // The history is oldest first: the last row that isn't a bonus (GE:543-558).
  for (auto row = rows.value->rbegin(); row != rows.value->rend(); ++row)
  {
    if (row->type_id() != billing_api::TransactionType::InstantFixedDepositBonus)
    {
      return boxpp::ServiceResult<TransactionView>::of(transactionView(*row, true));
    }
  }

  // TODO(billing): today a 400 with code 0 (GE:560-563); here the endpoint's 404.
  return boxpp::ServiceResult<TransactionView>::ofError(notFound("could not find transaction for transactionUuid: " + uuid.value()));
}

} // namespace billing::transactions
