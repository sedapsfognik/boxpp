#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>

#include <boxpp/service/ResultMacros.hpp>

// Today's POST /private/transactions/:id/receipt (setTransactionReceipt, GE:650-692): names the receipt on every
// row of the payment. No such payment (no row changed) answers 404, a database that failed 503.

boxpp::ServiceResult<void> BillingService::setReceipt(const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept
{
  const auto updated = TRY(getStorage().write<std::uint64_t>(
    [&uuid, &receipt](billing::BillingTx& tx)
    {
      return boxpp::ServiceResult<std::uint64_t>::of(tx.setReceipt(uuid, receipt));
    }));

  return updated == 0 ? boxpp::ServiceResult<void>::ofError(billing::notFound("Resource not found")) : boxpp::ServiceResult<void>::of();
}
