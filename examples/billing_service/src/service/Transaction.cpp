#include "billing/transactions/TransactionReads.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<TransactionView> BillingService::transaction(const boxpp::Uuid& uuid) noexcept
{
  return answered(billing::transactions::transaction(*this, uuid), as404Or503);
}
