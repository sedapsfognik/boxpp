#include "billing/transactions/TransactionHistory.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<TransactionReport> BillingService::formattedTransactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  return answered(billing::transactions::transactionReport(*this, player, search), as400Or503);
}
