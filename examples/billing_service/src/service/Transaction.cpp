#include "logic/core/ServiceErrors.hpp"
#include "logic/transactions/TransactionViews.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's POST /public/transaction (requestTransaction, GE:530-648; §1.8). No such payment answers 404, a database
// that failed 503. TODO(billing): today anyone may read any payment by its uuid, with no authentication (bug B14);
// the public server's API key is the only check here, the path names no player to compare with.

boxpp::ServiceResult<TransactionView> BillingService::getTransaction(const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> history = getStorage().getHistory(uuid);
  if (!history.ok())
  {
    return boxpp::ServiceResult<TransactionView>::ofError(as404Or503(boxpp::asServiceError(boxpp::errorOf(history))));
  }

  const boxpp::ServiceResult<TransactionView> transactionOf = getTransactionOf(uuid, *history.value);
  return transactionOf.ok() ? transactionOf : boxpp::ServiceResult<TransactionView>::ofError(as404Or503(*transactionOf.error));
}

boxpp::ServiceResult<TransactionView> BillingService::getTransactionOf(const boxpp::Uuid& uuid,
                                                                       const std::vector<PaymentTransactionData>& historyOldestFirst) noexcept
{
  // The last row that isn't a bonus (GE:543-558).
  for (auto row = historyOldestFirst.rbegin(); row != historyOldestFirst.rend(); ++row)
  {
    if (row->type_id() != billing_api::TransactionType::InstantFixedDepositBonus)
    {
      return boxpp::ServiceResult<TransactionView>::of(billing::transactions::getTransactionView(*row, true));
    }
  }

  // TODO(billing): today a 400 with code 0 (GE:560-563); here the endpoint's 404.
  return boxpp::ServiceResult<TransactionView>::ofError(billing::notFound("could not find transaction for transactionUuid: " + uuid.value()));
}
