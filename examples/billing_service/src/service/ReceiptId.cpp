#include "generated/cpp/models/ReceiptRefValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <optional>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's GET /public/transactions/:id/receipt-id (getTransactionReceiptId, GE:761-807). A read: a missing
// payment or receipt answers 200 with null (TODO(billing): today 404), a database that failed 503. TODO(billing): today the player's session is checked against
// the payment's player (403 Forbidden); the path names no player here, so nothing is (the public server's API key
// aside).

boxpp::ServiceResult<std::optional<ReceiptRef>> BillingService::getReceiptId(const boxpp::Uuid& uuid) noexcept
{
  const auto history = TRY(getStorage().getHistory(uuid));
  return boxpp::ServiceResult<std::optional<ReceiptRef>>::of(getReceiptRef(history));
}

std::optional<ReceiptRef> BillingService::getReceiptRef(const std::vector<PaymentTransactionData>& history) noexcept
{
  // Today's query takes the first row the database returns (GE:776-777); every row of a payment has the same
  // receipt (setReceipt names it on all of them).
  const PaymentTransactionData* const first = boxpp::firstOf(history);
  if (!first || !first->fiscalReceiptId())
  {
    return std::nullopt;
  }

  return billing::expectValid(ReceiptRefValidator::create({.uuid = *first->fiscalReceiptId()}), "ReceiptRef");
}
