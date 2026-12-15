#include "billing/payments/Recorder.hpp"

#include "billing/events/Events.hpp"
#include "billing/storage/BillingTx.hpp"

namespace billing::payments
{

Outcome<PaymentTransactionData>
record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row, const LedgerEffect& effect) noexcept
{
  const Outcome<PaymentTransactionData> stored = tx.appendRow(row);
  if (!stored.ok())
  {
    return stored;
  }
  if (const std::optional<BillingFailure> evented = events::rowRecorded(tx, settings, *stored.value))
  {
    return Outcome<PaymentTransactionData>::fail(*evented);
  }
  if (effect)
  {
    if (const std::optional<NewLedgerPostingData> posting = effect(*stored.value))
    {
      const Outcome<billing_api::OutboxRowId> owed = tx.addLedgerPosting(*posting);
      if (!owed.ok())
      {
        return Outcome<PaymentTransactionData>::fail(*owed.failure);
      }
    }
  }
  return stored;
}

Outcome<PaymentTransactionData> record(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept
{
  return record(tx, settings, row, LedgerEffect{});
}

} // namespace billing::payments
