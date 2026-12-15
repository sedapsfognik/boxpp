#include "billing/withdrawals/RefusedHold.hpp"

#include "billing/payments/Recorder.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/storage/PaymentRows.hpp"

namespace billing::withdrawals
{

std::optional<BillingFailure>
closeRefusedHold(BillingTx& tx, const BillingSettings& settings, const LedgerPostingData& posting, const PostingAnswer& answer) noexcept
{
  if (posting.call() != billing_api::LedgerCall::WithdrawalRequest)
  {
    return std::nullopt;
  }
  const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, posting.transaction_uuid());
  if (!latest.ok())
  {
    return latest.failure;
  }
  // Only a request still waiting: a manager may have acted on it meanwhile (the ledger then refuses that
  // action's posting too, and the outbox logs it).
  if (!*latest.value || (*latest.value)->type_id() != billing_api::TransactionType::WithdrawalRequestedByPlayer)
  {
    return std::nullopt;
  }
  NewPaymentTransactionData::Fields fields     = payments::nextRowFields(**latest.value, billing_api::TransactionType::WithdrawalRequestedByPlayerFailed);
  fields.payment_provider_response             = payments::payload("the ledger refused the hold: " + answer.error().value_or("no reason"));
  const Outcome<NewPaymentTransactionData> row = payments::newRow(fields);
  if (!row.ok())
  {
    return row.failure;
  }
  return payments::record(tx, settings, *row.value).failure;
}

} // namespace billing::withdrawals
