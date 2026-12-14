#include "ledger/templates/payments/PaymentLinks.hpp"

#include "ledger/templates/Links.hpp"

namespace ledger::templates::payments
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

std::optional<ExternalRefId> stateRowIdOf(const std::optional<DepositExtras>& extras) noexcept
{
  return extras ? extras->state_row_id() : std::nullopt;
}

std::optional<ExternalRefId> stateRowIdOf(const std::optional<WithdrawalExtras>& extras) noexcept
{
  return extras ? extras->state_row_id() : std::nullopt;
}

} // namespace ledger::templates::payments
