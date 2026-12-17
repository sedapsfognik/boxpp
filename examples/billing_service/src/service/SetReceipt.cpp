#include "billing/transactions/Receipts.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<void> BillingService::setReceipt(const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept
{
  return answered(billing::transactions::setReceipt(*this, uuid, receipt), as404Or503);
}
