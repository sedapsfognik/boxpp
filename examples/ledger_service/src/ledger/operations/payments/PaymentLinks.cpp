#include "ledger/operations/payments/PaymentLinks.hpp"

#include "ledger/operations/Links.hpp"

namespace ledger::operations::payments
{

std::vector<JournalEntryLink>
links(const boxpp::Uuid& transactionId, const std::optional<ExternalRefId>& stateRowId, const std::optional<ExternalRefId>& providerTxId) noexcept
{
  std::vector<JournalEntryLink> paymentLinks{paymentTransactionLink(transactionId)};
  if (stateRowId)
  {
    paymentLinks.push_back(paymentTransactionStateLink(*stateRowId));
  }

  if (providerTxId)
  {
    paymentLinks.push_back(providerTxLink(*providerTxId));
  }

  return paymentLinks;
}

} // namespace ledger::operations::payments
