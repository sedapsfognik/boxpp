#include "generated/cpp/models/ReceiptRefValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's GET /public/transactions/:id/receipt-id (getTransactionReceiptId, GE:761-807). A missing payment or
// receipt answers 404, a database that failed 503. TODO(billing): today the player's session is checked against
// the payment's player (403 Forbidden); the path names no player here, so nothing is (the public server's API key
// aside).

boxpp::ServiceResult<ReceiptRef> BillingService::getReceiptId(const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> history = getStorage().getHistory(uuid);
  if (!history.ok())
  {
    return boxpp::ServiceResult<ReceiptRef>::ofError(as404Or503(boxpp::asServiceError(boxpp::errorOf(history))));
  }

  const boxpp::ServiceResult<ReceiptRef> receiptRef = getReceiptRef(*history.value);
  return receiptRef.ok() ? receiptRef : boxpp::ServiceResult<ReceiptRef>::ofError(as404Or503(*receiptRef.error));
}

boxpp::ServiceResult<ReceiptRef> BillingService::getReceiptRef(const std::vector<PaymentTransactionData>& history) noexcept
{
  // Today's query takes the first row the database returns (GE:776-777); every row of a payment has the same
  // receipt (setReceipt names it on all of them).
  const PaymentTransactionData* const first = boxpp::firstOf(history);
  if (!first)
  {
    return boxpp::ServiceResult<ReceiptRef>::ofError(billing::notFound("Resource not found"));
  }

  if (!first->fiscal_receipt_id())
  {
    return boxpp::ServiceResult<ReceiptRef>::ofError(billing::notFound("Receipt not found"));
  }

  return boxpp::ServiceResult<ReceiptRef>::of(billing::expectValid(ReceiptRefValidator::create({.uuid = *first->fiscal_receipt_id()}), "ReceiptRef"));
}
