#include "billing/transactions/TransactionHistory.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<TransactionPage> BillingService::transactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  return answered(billing::transactions::transactionPage(*this, player, search), as400Or503);
}
