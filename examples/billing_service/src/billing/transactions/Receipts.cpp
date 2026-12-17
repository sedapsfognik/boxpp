#include "billing/transactions/Receipts.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/ReceiptRefValidator.hpp"

#include <cstdint>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::transactions
{

boxpp::ServiceResult<ReceiptRef> receiptId(BillingService& billing, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = billing.storage().history(uuid);
  if (!rows.ok())
  {
    return boxpp::ServiceResult<ReceiptRef>::ofError(boxpp::errorOf(rows));
  }

  // Today's query takes the first row the database returns (GE:776-777); every row of a payment has the same
  // receipt (setReceipt names it on all of them).
  const PaymentTransactionData* const first = boxpp::firstOf(*rows.value);
  if (!first)
  {
    return boxpp::ServiceResult<ReceiptRef>::ofError(notFound("Resource not found"));
  }

  if (!first->fiscal_receipt_id())
  {
    return boxpp::ServiceResult<ReceiptRef>::ofError(notFound("Receipt not found"));
  }

  return boxpp::ServiceResult<ReceiptRef>::of(expectValid(ReceiptRefValidator::create({.uuid = *first->fiscal_receipt_id()}), "ReceiptRef"));
}

std::optional<boxpp::ServiceError> setReceipt(BillingService& billing, const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept
{
  const boxpp::ServiceResult<std::uint64_t> updated = billing.storage().write<std::uint64_t>(
    [&uuid, &receipt](BillingTx& tx)
    {
      return boxpp::ServiceResult<std::uint64_t>::of(tx.setReceipt(uuid, receipt));
    });

  if (!updated.ok())
  {
    return updated.error;
  }

  if (*updated.value == 0)
  {
    return notFound("Resource not found");
  }

  return std::nullopt;
}

} // namespace billing::transactions
