#include "ledger/templates/payments/PaymentLinks.hpp"

#include "ledger/templates/Links.hpp"

namespace ledger::templates::payments
{

std::vector<JournalEntryLink> links(const boxpp::Uuid& transactionId, const std::optional<RefId>& stateRowId, const std::optional<RefId>& providerTxId) noexcept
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

std::optional<RefId> stateRowIdOf(const std::optional<DepositExtras>& extras) noexcept
{
  return extras ? extras->state_row_id() : std::nullopt;
}

std::optional<RefId> stateRowIdOf(const std::optional<WithdrawalExtras>& extras) noexcept
{
  return extras ? extras->state_row_id() : std::nullopt;
}

} // namespace ledger::templates::payments
