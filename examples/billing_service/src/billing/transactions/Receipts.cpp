#include "billing/transactions/Receipts.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/models/ReceiptRefValidator.hpp"

#include <cstdint>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace billing::transactions
{

Outcome<ReceiptRef> receiptId(Billing& billing, const boxpp::Uuid& uuid) noexcept
{
  const Outcome<std::vector<PaymentTransactionData>> rows = billing.storage().read<std::vector<PaymentTransactionData>>(
    [&uuid](BillingTx& tx)
    {
      return storage::history(tx, uuid);
    });
  if (!rows.ok())
  {
    return Outcome<ReceiptRef>::fail(*rows.failure);
  }
  // Today's query takes the first row the database returns (GE:776-777); every row of a payment has the same
  // receipt (setReceipt names it on all of them).
  const PaymentTransactionData* const first = boxpp::firstOf(*rows.value);
  if (!first)
  {
    return Outcome<ReceiptRef>::fail(notFound("Resource not found"));
  }
  if (!first->fiscal_receipt_id())
  {
    return Outcome<ReceiptRef>::fail(notFound("Receipt not found"));
  }
  return Outcome<ReceiptRef>::of(expectValid(ReceiptRefValidator::create(ReceiptRef::Fields{.uuid = *first->fiscal_receipt_id()}), "ReceiptRef"));
}

std::optional<BillingFailure> setReceipt(Billing& billing, const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept
{
  const Outcome<std::uint64_t> updated = billing.storage().write<std::uint64_t>(
    [&uuid, &receipt](BillingTx& tx)
    {
      return storage::setReceipt(tx, uuid, receipt);
    });
  if (!updated.ok())
  {
    return updated.failure;
  }
  if (*updated.value == 0)
  {
    return notFound("Resource not found");
  }
  return std::nullopt;
}

} // namespace billing::transactions
