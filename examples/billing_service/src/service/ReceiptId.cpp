#include "billing/transactions/Receipts.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<ReceiptRef> BillingService::receiptId(const boxpp::Uuid& uuid) noexcept
{
  return answered(billing::transactions::receiptId(*this, uuid), as404Or503);
}
