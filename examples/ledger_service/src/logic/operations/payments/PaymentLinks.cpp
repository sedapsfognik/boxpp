#include "logic/operations/payments/PaymentLinks.hpp"

#include "logic/operations/Links.hpp"

namespace ledger::operations::payments
{

std::vector<JournalEntryLink>
getLinks(const boxpp::Uuid& transactionId, const std::optional<ExternalRefId>& stateRowId, const std::optional<ExternalRefId>& providerTxId) noexcept
{
  std::vector<JournalEntryLink> paymentLinks{getPaymentTransactionLink(transactionId)};
  if (stateRowId)
  {
    paymentLinks.push_back(getPaymentTransactionStateLink(*stateRowId));
  }

  if (providerTxId)
  {
    paymentLinks.push_back(getProviderTxLink(*providerTxId));
  }

  return paymentLinks;
}

} // namespace ledger::operations::payments
