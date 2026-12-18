#include "logic/core/ServiceErrors.hpp"
#include "logic/transactions/TransactionViews.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's POST /public/transaction (requestTransaction, GE:530-648; §1.8). A read: no such payment answers 200
// with null (spec-dialect.md, "Decided": a read answers null, a command on a missing record 404), a database
// that failed 503. TODO(billing): today anyone may read any payment by its uuid, with no authentication (bug B14);
// the public server's API key is the only check here, the path names no player to compare with.

boxpp::ServiceResult<std::optional<TransactionView>> BillingService::getTransaction(const boxpp::Uuid& uuid) noexcept
{
  const auto history = TRY(getStorage().getHistory(uuid));
  return boxpp::ServiceResult<std::optional<TransactionView>>::of(getTransactionOf(history));
}

std::optional<TransactionView> BillingService::getTransactionOf(const std::vector<PaymentTransactionData>& historyOldestFirst) noexcept
{
  // The last row that isn't a bonus (GE:543-558).
  for (auto row = historyOldestFirst.rbegin(); row != historyOldestFirst.rend(); ++row)
  {
    if (row->typeId() != billing_api::TransactionType::InstantFixedDepositBonus)
    {
      return billing::transactions::getTransactionView(*row, true);
    }
  }

  // TODO(billing): today a 400 with code 0 (GE:560-563); here 200 with null.
  return std::nullopt;
}
