#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>

// Today's POST /private/transactions/:id/receipt (setTransactionReceipt, GE:650-692): names the receipt on every
// row of the payment. No such payment (no row changed) answers 404, a database that failed 503.

boxpp::ServiceResult<void> BillingService::setReceipt(const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept
{
  const boxpp::ServiceResult<std::uint64_t> updated = getStorage().write<std::uint64_t>(
    [&uuid, &receipt](billing::BillingTx& tx)
    {
      return boxpp::ServiceResult<std::uint64_t>::of(tx.setReceipt(uuid, receipt));
    });

  if (!updated.ok())
  {
    return boxpp::ServiceResult<void>::ofError(as404Or503(*updated.error));
  }

  return *updated.value == 0 ? boxpp::ServiceResult<void>::ofError(as404Or503(billing::notFound("Resource not found"))) : boxpp::ServiceResult<void>::of();
}
